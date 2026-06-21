#pragma once

#include "irestreamer.h"

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/frame.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

#ifdef Q_OS_WIN32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <netdb.h>
#endif

#include <QTcpSocket>
#include <QTcpServer>
#include <QUrl>
#include <QUrlQuery>
#include <QMutex>
#include <QWaitCondition>
#include <QAtomicInt>
#include <QQueue>
#include <QByteArray>
#include <atomic>

struct PendingPacket {
    QByteArray data;
    bool isKeyFrame;
    int64_t pts;

    PendingPacket() : isKeyFrame(false), pts(0) {}
    PendingPacket(const QByteArray& d, bool kf, int64_t p)
        : data(d), isKeyFrame(kf), pts(p) {}
};

class FfmpegRestreamer : public IRestreamer {
    Q_OBJECT
public:
    explicit FfmpegRestreamer(QObject* parent = nullptr);
    ~FfmpegRestreamer() override;

    bool start(const RestreamChannelConfig& config,
               int videoFormat, int width, int height,
               int frameRate) override;

    void pushEncodedData(const uint8_t* data, int size,
                          bool isKeyFrame, int64_t pts) override;

    void pushDecodedFrame(AVFrame* frame) override;

    void stop() override;
    bool isRunning() const override { return m_running; }
    int64_t bytesSent() const override { return m_bytesSent; }
    int droppedFrames() const override { return m_droppedFrames; }

public Q_SLOTS:
    void executeWorkerLoop();

private slots:
    void onTcpConnected();
    void onTcpDisconnected();
    void onTcpError(QAbstractSocket::SocketError error);
    void onNewTcpConnection();

private:
    void workerLoop();
    void processPassthrough();
    void processTranscode();

    bool openUdpSocket(const QString& host, int port);
    bool openTcpSocket(const QString& host, int port);
    bool openTcpServer(int port);
    bool openSrtSocket(const QString& host, int port, int latencyMs, const QString& passphrase);
    bool openRawSocketPassthrough(const QString& url);
    void closeNetwork();
    int sendRawData(const uint8_t* data, int size);

    bool initEncoder();
    void cleanupEncoder();
    bool encodeAndSendFrame(AVFrame* inputFrame);

    static AVCodecID videoFormatToCodecId(int videoFormat);

    RestreamChannelConfig m_config;
    int m_videoFormat = 0;
    int m_width = 0;
    int m_height = 0;
    int m_frameRate = 0;

    std::atomic<bool> m_running{false};
    std::atomic<int64_t> m_bytesSent{0};
    std::atomic<int> m_droppedFrames{0};

    enum TransportType { TransportNone, TransportUdp, TransportTcp, TransportSrt };
    TransportType m_transport = TransportNone;

#ifdef Q_OS_WIN32
    SOCKET m_udpSocket = INVALID_SOCKET;
#else
    int m_udpSocket = -1;
#endif
    struct sockaddr_in m_udpDestAddr;
    QTcpSocket* m_tcpSocket = nullptr;
    QTcpServer* m_tcpServer = nullptr;
    QList<QTcpSocket*> m_tcpClients;

    QMutex m_queueMutex;
    QWaitCondition m_queueCond;
    QQueue<PendingPacket> m_packetQueue;
    QQueue<AVFrame*> m_frameQueue;
    static const int kMaxQueueSize = 120;

    AVCodecContext* m_encoderCtx = nullptr;
    SwsContext* m_swsCtx = nullptr;
    AVPacket* m_encPkt = nullptr;
    AVFrame* m_scaledFrame = nullptr;
    int64_t m_frameIndex = 0;
};
