#include "restreamguibackend.h"
#include "restream/restreammanager.h"
#include <QUuid>
#include <QtDebug>

RestreamGuiBackend::RestreamGuiBackend(QObject* parent)
    : QObject(parent)
{
    connect(RestreamManager::instance(), &RestreamManager::channelStatusChanged,
            this, &RestreamGuiBackend::onManagerChannelStatusChanged);
}

QVariantList RestreamGuiBackend::channelModel() const
{
    return RestreamManager::instance()->channelStatusList();
}

QStringList RestreamGuiBackend::protocolNames() const
{
    return { "UDP", "TCP", "SRT", "RTMP", "RTSP" };
}

QStringList RestreamGuiBackend::modeNames() const
{
    return { "Passthrough", "Transcode" };
}

QString RestreamGuiBackend::addChannel()
{
    RestreamChannelConfig cfg;
    cfg.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    cfg.enabled = false;
    cfg.protocol = RestreamProtocol::UDP;
    cfg.mode = RestreamMode::Passthrough;
    cfg.targetUrl = "udp://127.0.0.1:6000";
    RestreamManager::instance()->addChannel(cfg);
    emit channelModelChanged();
    return cfg.id;
}

void RestreamGuiBackend::removeChannel(const QString& channelId)
{
    RestreamManager::instance()->removeChannel(channelId);
    emit channelModelChanged();
}

void RestreamGuiBackend::updateChannel(const QVariantMap& cfg)
{
    RestreamChannelConfig config;
    config.id            = cfg["id"].toString();
    config.enabled       = cfg["enabled"].toBool();
    config.protocol      = static_cast<RestreamProtocol>(cfg["protocol"].toInt());
    config.mode          = static_cast<RestreamMode>(cfg["mode"].toInt());
    config.targetUrl     = cfg["targetUrl"].toString();
    config.username      = cfg["username"].toString();
    config.password      = cfg["password"].toString();
    config.serverMode    = cfg["serverMode"].toBool();
    config.outputWidth   = cfg["outputWidth"].toInt();
    config.outputHeight  = cfg["outputHeight"].toInt();
    config.outputBitrate = cfg["outputBitrate"].toInt();
    config.encoderName   = cfg["encoderName"].toString();
    config.srtLatencyMs  = cfg["srtLatencyMs"].toInt();
    if (config.srtLatencyMs <= 0) config.srtLatencyMs = 20;
    config.srtPassphrase = cfg["srtPassphrase"].toString();
    RestreamManager::instance()->updateChannel(config);
    emit channelModelChanged();
}

QVariantMap RestreamGuiBackend::getChannel(const QString& channelId)
{
    return RestreamManager::instance()->getChannel(channelId);
}

void RestreamGuiBackend::startChannel(const QString& channelId)
{
    bool ok = RestreamManager::instance()->startChannel(channelId);
    if (!ok) {
        emit errorOccurred(QString("Failed to start channel %1").arg(channelId));
    }
    emit channelModelChanged();
}

void RestreamGuiBackend::stopChannel(const QString& channelId)
{
    RestreamManager::instance()->stopChannel(channelId);
    emit channelModelChanged();
}

void RestreamGuiBackend::stopAll()
{
    RestreamManager::instance()->stopAll();
    emit channelModelChanged();
}

void RestreamGuiBackend::refreshChannelModel()
{
    emit channelModelChanged();
}

void RestreamGuiBackend::onManagerChannelStatusChanged(const QString& channelId, const QString& status)
{
    emit channelStatusChanged(channelId, status);
}
