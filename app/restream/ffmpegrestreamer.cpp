#include "ffmpegrestreamer.h"
#include <QCoreApplication>
#include <QtDebug>
#include <QThread>

#ifdef Q_OS_WIN32
#include <windows.h>
static bool s_wsaInitialized = false;
static void ensureWsa()
{
    if (!s_wsaInitialized) {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        s_wsaInitialized = true;
    }
}
#define SOCKET_ERR SOCKET_ERROR
#define CLOSE_SOCKET closesocket
#define GET_ERR WSAGetLastError()
#else
#define SOCKET_ERR -1
#define CLOSE_SOCKET close
#define GET_ERR errno
#include <cstring>
#include <cerrno>
#endif

extern "C" {
#include <Limelight.h>
}

FfmpegRestreamer::FfmpegRestreamer(QObject* parent)
    : IRestreamer(parent)
{
#ifdef Q_OS_WIN32
    ensureWsa();
#endif
}

FfmpegRestreamer::~FfmpegRestreamer()
{
    stop();
}

AVCodecID FfmpegRestreamer::videoFormatToCodecId(int videoFormat)
{
    if (videoFormat & VIDEO_FORMAT_MASK_H264) return AV_CODEC_ID_H264;
    if (videoFormat & VIDEO_FORMAT_MASK_H265) return AV_CODEC_ID_HEVC;
    if (videoFormat & VIDEO_FORMAT_MASK_AV1)  return AV_CODEC_ID_AV1;
    return AV_CODEC_ID_H264;
}

bool FfmpegRestreamer::start(const RestreamChannelConfig& config,
                               int videoFormat, int width, int height,
                               int frameRate)
{
    if (m_running) stop();

    m_config = config;
    m_videoFormat = videoFormat;
    m_width = width;
    m_height = height;
    m_frameRate = frameRate;
    m_frameIndex = 0;

    m_bytesSent = 0;
    m_droppedFrames = 0;

    if (m_config.mode == RestreamMode::Transcode) {
        if (m_config.outputWidth <= 0) m_config.outputWidth = m_width;
        if (m_config.outputHeight <= 0) m_config.outputHeight = m_height;
        if (m_config.outputBitrate <= 0)
            m_config.outputBitrate = m_config.outputWidth * m_config.outputHeight * m_frameRate / 2000;

        if (!initEncoder()) {
            emit errorOccurred("Failed to initialize encoder for transcode mode");
            return false;
        }
    }

    bool ok = openRawSocketPassthrough(m_config.targetUrl);
    if (!ok) {
        if (m_config.mode == RestreamMode::Transcode) cleanupEncoder();
        emit errorOccurred(QString("Failed to open transport to %1").arg(m_config.targetUrl));
        return false;
    }

    m_running = true;
    emit statusChanged(QString("Connected"));
    return true;
}

bool FfmpegRestreamer::initEncoder()
{
    AVCodecID codecId = videoFormatToCodecId(m_videoFormat);

    const AVCodec* encoder = nullptr;
    if (!m_config.encoderName.isEmpty()) {
        encoder = avcodec_find_encoder_by_name(m_config.encoderName.toUtf8().constData());
    }

    if (!encoder) {
#ifdef Q_OS_WIN32
        encoder = avcodec_find_encoder_by_name("h264_nvenc");
        if (!encoder) encoder = avcodec_find_encoder_by_name("h264_amf");
        if (!encoder) encoder = avcodec_find_encoder_by_name("h264_qsv");
#endif
        if (!encoder) encoder = avcodec_find_encoder(AV_CODEC_ID_H264);
        if (!encoder) encoder = avcodec_find_encoder(codecId);
    }

    if (!encoder) {
        qWarning() << "Restream: no suitable encoder found";
        return false;
    }

    qInfo() << "Restream: using encoder" << encoder->name;

    m_encoderCtx = avcodec_alloc_context3(encoder);
    if (!m_encoderCtx) return false;

    m_encoderCtx->width = m_config.outputWidth;
    m_encoderCtx->height = m_config.outputHeight;
    m_encoderCtx->time_base = AVRational{1, m_frameRate};
    m_encoderCtx->framerate = AVRational{m_frameRate, 1};
    m_encoderCtx->bit_rate = static_cast<int64_t>(m_config.outputBitrate) * 1000;
    m_encoderCtx->pix_fmt = AV_PIX_FMT_YUV420P;
    m_encoderCtx->gop_size = m_frameRate;
    m_encoderCtx->max_b_frames = 0;
    m_encoderCtx->flags |= AV_CODEC_FLAG_LOW_DELAY;

    AVDictionary* opts = nullptr;
    av_dict_set(&opts, "preset", "ultrafast", 0);
    av_dict_set(&opts, "tune", "zerolatency", 0);
    av_dict_set(&opts, "rc", "cbr", 0);

    int ret = avcodec_open2(m_encoderCtx, encoder, &opts);
    av_dict_free(&opts);
    if (ret < 0) {
        qWarning() << "Restream: failed to open encoder:" << ret;
        avcodec_free_context(&m_encoderCtx);
        return false;
    }

    m_encPkt = av_packet_alloc();

    if (m_width != m_config.outputWidth || m_height != m_config.outputHeight) {
        m_scaledFrame = av_frame_alloc();
        m_scaledFrame->format = m_encoderCtx->pix_fmt;
        m_scaledFrame->width = m_config.outputWidth;
        m_scaledFrame->height = m_config.outputHeight;
        av_frame_get_buffer(m_scaledFrame, 0);

        m_swsCtx = sws_getContext(m_width, m_height, AV_PIX_FMT_YUV420P,
                                   m_config.outputWidth, m_config.outputHeight,
                                   m_encoderCtx->pix_fmt,
                                   SWS_BILINEAR, nullptr, nullptr, nullptr);
    }

    return true;
}

void FfmpegRestreamer::cleanupEncoder()
{
    if (m_encoderCtx) {
        avcodec_send_frame(m_encoderCtx, nullptr);
        AVPacket* pkt = av_packet_alloc();
        while (avcodec_receive_packet(m_encoderCtx, pkt) == 0) {
            sendRawData(pkt->data, pkt->size);
            av_packet_unref(pkt);
        }
        av_packet_free(&pkt);
        avcodec_free_context(&m_encoderCtx);
    }
    av_packet_free(&m_encPkt);
    m_encPkt = nullptr;

    sws_freeContext(m_swsCtx);
    m_swsCtx = nullptr;

    av_frame_free(&m_scaledFrame);
    m_scaledFrame = nullptr;

    while (!m_frameQueue.isEmpty()) {
        AVFrame* tmp = m_frameQueue.dequeue();
        av_frame_free(&tmp);
    }
}

bool FfmpegRestreamer::encodeAndSendFrame(AVFrame* inputFrame)
{
    if (!m_encoderCtx || !m_encPkt) return false;

    AVFrame* frameToEncode = inputFrame;

    if (m_swsCtx && m_scaledFrame) {
        sws_scale(m_swsCtx,
                  inputFrame->data, inputFrame->linesize,
                  0, inputFrame->height,
                  m_scaledFrame->data, m_scaledFrame->linesize);
        m_scaledFrame->pts = inputFrame->pts;
        frameToEncode = m_scaledFrame;
    }

    int ret = avcodec_send_frame(m_encoderCtx, frameToEncode);
    if (ret < 0 && ret != AVERROR(EAGAIN)) {
        return false;
    }

    while (avcodec_receive_packet(m_encoderCtx, m_encPkt) == 0) {
        int sent = sendRawData(m_encPkt->data, m_encPkt->size);
        if (sent > 0) m_bytesSent += sent;
        av_packet_unref(m_encPkt);
    }

    return true;
}

bool FfmpegRestreamer::openRawSocketPassthrough(const QString& urlStr)
{
    QString fullUrl = urlStr;

    if (!m_config.username.isEmpty() && !fullUrl.contains('@')) {
        QString cred = m_config.username;
        if (!m_config.password.isEmpty()) {
            cred += ":" + m_config.password;
        }
        fullUrl.replace("://", "://" + cred + "@");
    }

    QUrl url(fullUrl, QUrl::StrictMode);
    if (!url.isValid()) {
        url = QUrl(QString("udp://%1").arg(fullUrl), QUrl::StrictMode);
        if (!url.isValid()) {
            qWarning() << "Restream: invalid URL" << urlStr;
            return false;
        }
    }

    QString userFromUrl = url.userName();
    QString passFromUrl = url.password();
    QString actualUser = !userFromUrl.isEmpty() ? userFromUrl : m_config.username;
    QString actualPass = !passFromUrl.isEmpty() ? passFromUrl : m_config.password;

    QString scheme = url.scheme().toLower();
    QString host = url.host();
    int port = url.port();

    if (port <= 0) {
        if (scheme == "udp") port = 6000;
        else if (scheme == "tcp") port = 6000;
        else if (scheme == "srt") port = 6000;
        else if (scheme == "rtmp") port = 1935;
        else if (scheme == "rtsp") port = 8554;
        else port = 6000;
    }

    if (scheme == "udp") {
        return openUdpSocket(host, port);
    }
    else if (scheme == "tcp") {
        if (m_config.serverMode) {
            return openTcpServer(port);
        }
        return openTcpSocket(host, port);
    }
    else if (scheme == "srt") {
        if (m_config.serverMode) {
            int latencyMs = m_config.srtLatencyMs;
            QString passphrase = m_config.srtPassphrase;
            QUrlQuery query(url);
            if (query.hasQueryItem("latency")) latencyMs = query.queryItemValue("latency").toInt();
            if (query.hasQueryItem("passphrase")) passphrase = query.queryItemValue("passphrase");
            return openSrtSocket(host, port, latencyMs, passphrase);
        }
        int latencyMs = m_config.srtLatencyMs;
        QString passphrase = m_config.srtPassphrase;

        QString latencyStr;
        QUrlQuery query(url);
        if (query.hasQueryItem("latency")) {
            latencyMs = query.queryItemValue("latency").toInt();
        }
        if (query.hasQueryItem("passphrase")) {
            passphrase = query.queryItemValue("passphrase");
        }

        return openSrtSocket(host, port, latencyMs, passphrase);
    }
    else {
        qWarning() << "Restream: unsupported protocol" << scheme << "- needs avformat";
        emit errorOccurred(QString("Protocol '%1' requires FFmpeg avformat library").arg(scheme));
        return false;
    }
}

bool FfmpegRestreamer::openUdpSocket(const QString& host, int port)
{
#ifdef Q_OS_WIN32
    ensureWsa();
    m_udpSocket = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (m_udpSocket == INVALID_SOCKET) {
#else
    m_udpSocket = socket(AF_INET, SOCK_DGRAM, 0);
    if (m_udpSocket < 0) {
#endif
        qWarning() << "Restream: UDP socket() failed:" << GET_ERR;
        return false;
    }

    int sendBufSize = 1024 * 1024;
    setsockopt(m_udpSocket, SOL_SOCKET, SO_SNDBUF,
               reinterpret_cast<const char*>(&sendBufSize), sizeof(sendBufSize));

    memset(&m_udpDestAddr, 0, sizeof(m_udpDestAddr));
    m_udpDestAddr.sin_family = AF_INET;
    m_udpDestAddr.sin_port = htons(static_cast<uint16_t>(port));

    struct addrinfo hints, *result = nullptr;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;

    int ret = getaddrinfo(host.toUtf8().constData(), nullptr, &hints, &result);
    if (ret != 0 || !result) {
        qWarning() << "Restream: getaddrinfo failed for" << host;
        CLOSE_SOCKET(m_udpSocket);
        return false;
    }

    struct sockaddr_in* addr = reinterpret_cast<struct sockaddr_in*>(result->ai_addr);
    m_udpDestAddr.sin_addr = addr->sin_addr;
    freeaddrinfo(result);

    m_transport = TransportUdp;
    qInfo() << "Restream: UDP socket opened →" << host << ":" << port;
    return true;
}

bool FfmpegRestreamer::openTcpSocket(const QString& host, int port)
{
    m_tcpSocket = new QTcpSocket(nullptr);

    connect(m_tcpSocket, &QTcpSocket::connected, this, &FfmpegRestreamer::onTcpConnected);
    connect(m_tcpSocket, &QTcpSocket::disconnected, this, &FfmpegRestreamer::onTcpDisconnected);
    connect(m_tcpSocket, &QTcpSocket::errorOccurred, this, &FfmpegRestreamer::onTcpError);

    m_tcpSocket->connectToHost(host, port);
    if (!m_tcpSocket->waitForConnected(5000)) {
        qWarning() << "Restream: TCP connect failed:" << m_tcpSocket->errorString();
        delete m_tcpSocket;
        m_tcpSocket = nullptr;
        return false;
    }

    int sendBufSize = 1024 * 1024;
    m_tcpSocket->setSocketOption(QAbstractSocket::SendBufferSizeSocketOption, sendBufSize);

    m_transport = TransportTcp;
    qInfo() << "Restream: TCP socket opened →" << host << ":" << port;
    return true;
}

bool FfmpegRestreamer::openTcpServer(int port)
{
    m_tcpServer = new QTcpServer(nullptr);
    connect(m_tcpServer, &QTcpServer::newConnection, this, &FfmpegRestreamer::onNewTcpConnection);

    if (!m_tcpServer->listen(QHostAddress::Any, port)) {
        qWarning() << "Restream: TCP server listen failed:" << m_tcpServer->errorString();
        delete m_tcpServer;
        m_tcpServer = nullptr;
        return false;
    }

    m_transport = TransportTcp;
    qInfo() << "Restream: TCP server listening on port" << port;
    emit statusChanged(QString("TCP Server listening on port %1").arg(port));
    return true;
}

void FfmpegRestreamer::onNewTcpConnection()
{
    while (m_tcpServer && m_tcpServer->hasPendingConnections()) {
        QTcpSocket* client = m_tcpServer->nextPendingConnection();
        if (!client) continue;

        int sendBufSize = 1024 * 1024;
        client->setSocketOption(QAbstractSocket::SendBufferSizeSocketOption, sendBufSize);

        connect(client, &QTcpSocket::disconnected, this, [this, client]() {
            m_tcpClients.removeAll(client);
            client->deleteLater();
            qInfo() << "Restream: TCP client disconnected, remaining:" << m_tcpClients.size();
        });
        connect(client, &QTcpSocket::errorOccurred, this, [this, client](QAbstractSocket::SocketError) {
            m_tcpClients.removeAll(client);
            client->deleteLater();
        });

        m_tcpClients.append(client);
        qInfo() << "Restream: TCP client connected from" << client->peerAddress().toString()
                << "total clients:" << m_tcpClients.size();
    }
}

bool FfmpegRestreamer::openSrtSocket(const QString& host, int port,
                                       int latencyMs, const QString& passphrase)
{
    Q_UNUSED(host)
    Q_UNUSED(port)
    Q_UNUSED(latencyMs)
    Q_UNUSED(passphrase)

    qWarning() << "Restream: SRT not available without libsrt or avformat with SRT support";
    emit errorOccurred("SRT protocol requires libsrt. Please install libsrt or use UDP/TCP.");
    return false;
}

void FfmpegRestreamer::pushEncodedData(const uint8_t* data, int size,
                                         bool isKeyFrame, int64_t pts)
{
    if (!m_running) return;

    if (m_config.mode == RestreamMode::Transcode) {
        return;
    }

    QMutexLocker locker(&m_queueMutex);

    if (m_packetQueue.size() >= kMaxQueueSize) {
        m_packetQueue.dequeue();
        m_droppedFrames++;
    }

    QByteArray copy(reinterpret_cast<const char*>(data), size);
    m_packetQueue.enqueue(PendingPacket(copy, isKeyFrame, pts));

    m_queueCond.wakeOne();
}

void FfmpegRestreamer::pushDecodedFrame(AVFrame* frame)
{
    if (!m_running) return;
    if (m_config.mode != RestreamMode::Transcode) return;

    AVFrame* clone = av_frame_clone(frame);
    if (!clone) return;

    QMutexLocker locker(&m_queueMutex);

    if (m_frameQueue.size() >= kMaxQueueSize) {
        AVFrame* dropped = m_frameQueue.dequeue();
        av_frame_free(&dropped);
        m_droppedFrames++;
    }

    m_frameQueue.enqueue(clone);
    m_queueCond.wakeOne();
}

void FfmpegRestreamer::stop()
{
    if (!m_running) return;

    m_running = false;
    m_queueCond.wakeAll();

    if (m_config.mode == RestreamMode::Transcode) {
        cleanupEncoder();
    }

    closeNetwork();

    emit statusChanged(QString("Stopped"));
}

void FfmpegRestreamer::closeNetwork()
{
    if (m_transport == TransportUdp) {
#ifdef Q_OS_WIN32
        if (m_udpSocket != INVALID_SOCKET) {
            CLOSE_SOCKET(m_udpSocket);
            m_udpSocket = INVALID_SOCKET;
        }
#else
        if (m_udpSocket >= 0) {
            CLOSE_SOCKET(m_udpSocket);
            m_udpSocket = -1;
        }
#endif
    }
    else if (m_transport == TransportTcp) {
        if (m_tcpServer) {
            m_tcpServer->close();
            for (auto* client : m_tcpClients) {
                client->disconnectFromHost();
            }
            m_tcpClients.clear();
            m_tcpServer->deleteLater();
            m_tcpServer = nullptr;
        }
        if (m_tcpSocket) {
            m_tcpSocket->disconnectFromHost();
            if (m_tcpSocket->state() != QAbstractSocket::UnconnectedState) {
                m_tcpSocket->waitForDisconnected(1000);
            }
            m_tcpSocket->deleteLater();
            m_tcpSocket = nullptr;
        }
    }
    m_transport = TransportNone;
}

int FfmpegRestreamer::sendRawData(const uint8_t* data, int size)
{
    if (m_transport == TransportUdp) {
        int sent = sendto(m_udpSocket,
                          reinterpret_cast<const char*>(data), size, 0,
                          reinterpret_cast<const struct sockaddr*>(&m_udpDestAddr),
                          sizeof(m_udpDestAddr));

        if (sent == SOCKET_ERR) {
            qWarning() << "Restream: UDP sendto failed:" << GET_ERR;
        }
        return sent;
    }
    else if (m_transport == TransportTcp) {
        if (m_tcpServer && !m_tcpClients.isEmpty()) {
            int totalWritten = 0;
            QList<QTcpSocket*> deadClients;
            for (auto* client : m_tcpClients) {
                if (client->state() == QAbstractSocket::ConnectedState) {
                    qint64 written = client->write(reinterpret_cast<const char*>(data), size);
                    if (written > 0) totalWritten += static_cast<int>(written);
                } else {
                    deadClients.append(client);
                }
            }
            for (auto* c : deadClients) {
                m_tcpClients.removeAll(c);
                c->deleteLater();
            }
            return totalWritten > 0 ? totalWritten : 0;
        }
        if (m_tcpSocket && m_tcpSocket->state() == QAbstractSocket::ConnectedState) {
            qint64 written = m_tcpSocket->write(reinterpret_cast<const char*>(data), size);
            if (written < 0) return -1;
            return static_cast<int>(written);
        }
        return -1;
    }
    return -1;
}

void FfmpegRestreamer::executeWorkerLoop()
{
    workerLoop();
}

void FfmpegRestreamer::workerLoop()
{
    while (m_running) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QMutexLocker locker(&m_queueMutex);

        bool hasPackets = !m_packetQueue.isEmpty();
        bool hasFrames = !m_frameQueue.isEmpty();

        if (!hasPackets && !hasFrames) {
            m_queueCond.wait(&m_queueMutex, 100);
            continue;
        }

        if (m_config.mode == RestreamMode::Transcode) {
            if (!hasFrames) continue;
            AVFrame* frame = m_frameQueue.dequeue();
            locker.unlock();

            encodeAndSendFrame(frame);
            av_frame_free(&frame);
        }
        else {
            PendingPacket packet = m_packetQueue.dequeue();
            locker.unlock();

            int sent = sendRawData(reinterpret_cast<const uint8_t*>(packet.data.constData()),
                                    packet.data.size());
            if (sent > 0) {
                m_bytesSent += sent;
            }
        }
    }
}

void FfmpegRestreamer::onTcpConnected()
{
    emit statusChanged(QString("TCP Connected"));
}

void FfmpegRestreamer::onTcpDisconnected()
{
    emit statusChanged(QString("TCP Disconnected"));
    if (m_running) {
        m_running = false;
        emit errorOccurred("TCP connection lost");
    }
}

void FfmpegRestreamer::onTcpError(QAbstractSocket::SocketError error)
{
    Q_UNUSED(error)
    emit errorOccurred(QString("TCP error: %1").arg(m_tcpSocket ? m_tcpSocket->errorString() : "unknown"));
}
