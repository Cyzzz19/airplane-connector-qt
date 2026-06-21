#include "restreammanager.h"
#include <QSettings>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QUuid>
#include <QtDebug>

RestreamManager* RestreamManager::s_Instance = nullptr;

RestreamManager* RestreamManager::instance()
{
    if (!s_Instance) {
        s_Instance = new RestreamManager();
    }
    return s_Instance;
}

RestreamManager::RestreamManager(QObject* parent)
    : QObject(parent)
{
    loadConfigFromPreferences();
}

RestreamManager::~RestreamManager()
{
    stopAll();
}

void RestreamManager::registerFactory(RestreamProtocol protocol, RestreamerFactory factory)
{
    m_factories.insert(protocol, factory);
}

void RestreamManager::onEncodedDataReady(const uint8_t* data, int size,
                                          bool isKeyFrame, int64_t pts,
                                          int videoFormat, int width, int height, int fps)
{
    m_videoFormat = videoFormat;
    m_videoWidth = width;
    m_videoHeight = height;
    m_frameRate = fps;

    if (m_activeStreams.isEmpty()) return;

    QByteArray copy(reinterpret_cast<const char*>(data), size);
    EncodedPacketItem item = { copy, isKeyFrame, pts };

    QMutexLocker locker(&m_queueMutex);
    dispatchEncodedPacket(item);
}

void RestreamManager::onDecodedFrameReady(AVFrame* frame)
{
    if (m_activeStreams.isEmpty()) return;

    QMutexLocker locker(&m_queueMutex);
    dispatchDecodedFrame(frame);
}

void RestreamManager::dispatchEncodedPacket(const EncodedPacketItem& item)
{
    for (auto it = m_activeStreams.begin(); it != m_activeStreams.end(); ++it) {
        IRestreamer* r = it.value();
        if (r && r->isRunning()) {
            r->pushEncodedData(
                reinterpret_cast<const uint8_t*>(item.data.constData()),
                item.data.size(),
                item.isKeyFrame,
                item.pts);
        }
    }
}

void RestreamManager::dispatchDecodedFrame(AVFrame* frame)
{
    for (auto it = m_activeStreams.begin(); it != m_activeStreams.end(); ++it) {
        IRestreamer* r = it.value();
        if (r && r->isRunning()) {
            r->pushDecodedFrame(frame);
        }
    }
}

bool RestreamManager::startChannel(const QString& channelId)
{
    if (!m_channelConfigs.contains(channelId)) {
        qWarning() << "Restream: unknown channel" << channelId;
        return false;
    }

    const auto& config = m_channelConfigs[channelId];
    if (config.targetUrl.isEmpty()) {
        qWarning() << "Restream: empty target URL for channel" << channelId;
        return false;
    }

    if (m_activeStreams.contains(channelId)) {
        qInfo() << "Restream: channel" << channelId << "already running";
        return true;
    }

    if (!m_factories.contains(config.protocol)) {
        qWarning() << "Restream: no factory registered for protocol" << static_cast<int>(config.protocol);
        return false;
    }

    IRestreamer* restreamer = m_factories[config.protocol]();
    if (!restreamer) {
        qWarning() << "Restream: factory returned null";
        return false;
    }

    QThread* thread = new QThread(this);
    restreamer->moveToThread(thread);

    bool started = restreamer->start(config, m_videoFormat,
                                      m_videoWidth, m_videoHeight,
                                      m_frameRate);
    if (!started) {
        qWarning() << "Restream: failed to start channel" << channelId;
        delete restreamer;
        delete thread;
        return false;
    }

    connect(thread, &QThread::finished, restreamer, &QObject::deleteLater);
    connect(restreamer, &IRestreamer::statusChanged, this,
            [this, channelId](const QString& status) {
                emit channelStatusChanged(channelId, status);
            });

    m_activeStreams.insert(channelId, restreamer);
    m_workerThreads.insert(channelId, thread);

    connect(thread, &QThread::finished, restreamer, &QObject::deleteLater);
    connect(restreamer, &IRestreamer::statusChanged, this,
            [this, channelId](const QString& status) {
                emit channelStatusChanged(channelId, status);
            });

    thread->start();

    std::atomic<bool> startOk{false};
    QMetaObject::invokeMethod(restreamer, [restreamer, config, this, &startOk]() {
        startOk.store(restreamer->start(config, m_videoFormat,
                                         m_videoWidth, m_videoHeight,
                                         m_frameRate));
    }, Qt::BlockingQueuedConnection);

    if (!startOk.load()) {
        qWarning() << "Restream: failed to start channel" << channelId;
        IRestreamer* r = m_activeStreams.take(channelId);
        QThread* t = m_workerThreads.take(channelId);
        if (t) {
            t->quit();
            t->wait(3000);
            t->deleteLater();
        }
        return false;
    }

    QMetaObject::invokeMethod(restreamer, "executeWorkerLoop", Qt::QueuedConnection);

    qInfo() << "Restream: channel" << channelId << "started →" << config.targetUrl;
    updateAnyActive();
    return true;
}

void RestreamManager::stopChannel(const QString& channelId)
{
    if (!m_activeStreams.contains(channelId)) return;

    qInfo() << "Restream: stopping channel" << channelId;

    IRestreamer* r = m_activeStreams.take(channelId);
    QThread* t = m_workerThreads.take(channelId);

    if (r) {
        r->stop();
        QMetaObject::invokeMethod(r, "deleteLater", Qt::QueuedConnection);
    }
    if (t) {
        t->quit();
        t->wait(3000);
        t->deleteLater();
    }

    updateAnyActive();
}

void RestreamManager::stopAll()
{
    QStringList ids = m_activeStreams.keys();
    for (const auto& id : ids) {
        stopChannel(id);
    }
}

void RestreamManager::addChannel(const RestreamChannelConfig& config)
{
    QString id = config.id.isEmpty() ? QUuid::createUuid().toString(QUuid::WithoutBraces) : config.id;
    RestreamChannelConfig cfg = config;
    cfg.id = id;
    m_channelConfigs.insert(id, cfg);
    saveConfigToPreferences();
}

void RestreamManager::removeChannel(const QString& channelId)
{
    stopChannel(channelId);
    m_channelConfigs.remove(channelId);
    saveConfigToPreferences();
}

void RestreamManager::updateChannel(const RestreamChannelConfig& config)
{
    if (m_channelConfigs.contains(config.id)) {
        m_channelConfigs[config.id] = config;
        saveConfigToPreferences();
    }
}

QVariantMap RestreamManager::getChannel(const QString& channelId) const
{
    QVariantMap entry;
    if (!m_channelConfigs.contains(channelId)) return entry;

    const auto& cfg = m_channelConfigs[channelId];
    entry["id"]             = cfg.id;
    entry["enabled"]        = cfg.enabled;
    entry["protocol"]       = static_cast<int>(cfg.protocol);
    entry["mode"]           = static_cast<int>(cfg.mode);
    entry["targetUrl"]      = cfg.targetUrl;
    entry["username"]       = cfg.username;
    entry["password"]       = cfg.password;
    entry["serverMode"]     = cfg.serverMode;
    entry["outputWidth"]    = cfg.outputWidth;
    entry["outputHeight"]   = cfg.outputHeight;
    entry["outputBitrate"]  = cfg.outputBitrate;
    entry["encoderName"]    = cfg.encoderName;
    entry["srtLatencyMs"]   = cfg.srtLatencyMs;
    entry["srtPassphrase"]  = cfg.srtPassphrase;
    entry["running"]        = m_activeStreams.contains(cfg.id);
    return entry;
}

void RestreamManager::loadConfigFromPreferences()
{
    QSettings settings;
    QString jsonStr = settings.value("restreamChannels", QString()).toString();
    if (jsonStr.isEmpty()) return;

    QJsonDocument doc = QJsonDocument::fromJson(jsonStr.toUtf8());
    if (!doc.isArray()) return;

    QJsonArray arr = doc.array();
    m_channelConfigs.clear();
    for (const auto& val : arr) {
        QJsonObject obj = val.toObject();
        RestreamChannelConfig cfg;
        cfg.id             = obj["id"].toString();
        cfg.enabled        = obj["enabled"].toBool();
        cfg.protocol       = static_cast<RestreamProtocol>(obj["protocol"].toInt());
        cfg.mode           = static_cast<RestreamMode>(obj["mode"].toInt());
        cfg.targetUrl      = obj["targetUrl"].toString();
        cfg.username       = obj["username"].toString();
        cfg.password       = obj["password"].toString();
        cfg.serverMode     = obj["serverMode"].toBool();
        cfg.outputWidth    = obj["outputWidth"].toInt();
        cfg.outputHeight   = obj["outputHeight"].toInt();
        cfg.outputBitrate  = obj["outputBitrate"].toInt();
        cfg.encoderName    = obj["encoderName"].toString();
        cfg.srtLatencyMs   = obj["srtLatencyMs"].toInt(20);
        cfg.srtPassphrase  = obj["srtPassphrase"].toString();
        m_channelConfigs.insert(cfg.id, cfg);
    }
}

void RestreamManager::saveConfigToPreferences()
{
    QJsonArray arr;
    for (const auto& cfg : m_channelConfigs) {
        QJsonObject obj;
        obj["id"]             = cfg.id;
        obj["enabled"]        = cfg.enabled;
        obj["protocol"]       = static_cast<int>(cfg.protocol);
        obj["mode"]           = static_cast<int>(cfg.mode);
        obj["targetUrl"]      = cfg.targetUrl;
        obj["username"]       = cfg.username;
        obj["password"]       = cfg.password;
        obj["serverMode"]     = cfg.serverMode;
        obj["outputWidth"]    = cfg.outputWidth;
        obj["outputHeight"]   = cfg.outputHeight;
        obj["outputBitrate"]  = cfg.outputBitrate;
        obj["encoderName"]    = cfg.encoderName;
        obj["srtLatencyMs"]   = cfg.srtLatencyMs;
        obj["srtPassphrase"]  = cfg.srtPassphrase;
        arr.append(obj);
    }
    QJsonDocument doc(arr);
    QSettings settings;
    settings.setValue("restreamChannels", QString(doc.toJson(QJsonDocument::Compact)));
}

void RestreamManager::updateAnyActive()
{
    bool was = m_anyActive;
    m_anyActive = !m_activeStreams.isEmpty();
    if (was != m_anyActive) {
        emit anyActiveChanged();
    }
}

QVariantList RestreamManager::channelStatusList() const
{
    QVariantList list;
    for (const auto& cfg : m_channelConfigs) {
        QVariantMap entry = getChannel(cfg.id);
        list.append(entry);
    }
    return list;
}

QStringList RestreamManager::channelIds() const
{
    return m_channelConfigs.keys();
}
