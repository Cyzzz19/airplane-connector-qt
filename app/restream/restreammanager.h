#pragma once

#include <QObject>
#include <QMap>
#include <QThread>
#include <QMutex>
#include <QWaitCondition>
#include <QQueue>
#include <QByteArray>
#include <QVariantList>
#include <functional>
#include "restreamconfig.h"
#include "irestreamer.h"

struct AVFrame;

using RestreamerFactory = std::function<IRestreamer*()>;

struct EncodedPacketItem {
    QByteArray data;
    bool isKeyFrame;
    int64_t pts;
};

class RestreamManager : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool anyActive READ anyActive NOTIFY anyActiveChanged)

public:
    static RestreamManager* instance();

    void registerFactory(RestreamProtocol protocol, RestreamerFactory factory);

    void onEncodedDataReady(const uint8_t* data, int size,
                            bool isKeyFrame, int64_t pts,
                            int videoFormat, int width, int height, int fps);
    void onDecodedFrameReady(AVFrame* frame);

    Q_INVOKABLE bool startChannel(const QString& channelId);
    Q_INVOKABLE void stopChannel(const QString& channelId);
    Q_INVOKABLE void stopAll();
    Q_INVOKABLE QVariantList channelStatusList() const;

    Q_INVOKABLE void addChannel(const RestreamChannelConfig& config);
    Q_INVOKABLE void removeChannel(const QString& channelId);
    Q_INVOKABLE void updateChannel(const RestreamChannelConfig& config);
    Q_INVOKABLE QVariantMap getChannel(const QString& channelId) const;
    Q_INVOKABLE QStringList channelIds() const;

    QMap<QString, RestreamChannelConfig>& channelConfigs() { return m_channelConfigs; }
    const QMap<QString, RestreamChannelConfig>& channelConfigs() const { return m_channelConfigs; }

    bool anyActive() const { return m_anyActive; }

    void loadConfigFromPreferences();
    void saveConfigToPreferences();

signals:
    void anyActiveChanged();
    void channelStatusChanged(const QString& channelId, const QString& status);

private:
    explicit RestreamManager(QObject* parent = nullptr);
    ~RestreamManager() override;

    void dispatchEncodedPacket(const EncodedPacketItem& item);
    void dispatchDecodedFrame(AVFrame* frame);
    void updateAnyActive();

    static RestreamManager* s_Instance;

    QMap<RestreamProtocol, RestreamerFactory> m_factories;
    QMap<QString, RestreamChannelConfig> m_channelConfigs;
    QMap<QString, IRestreamer*> m_activeStreams;
    QMap<QString, QThread*> m_workerThreads;

    int m_videoFormat = 0;
    int m_videoWidth = 0;
    int m_videoHeight = 0;
    int m_frameRate = 0;

    QMutex m_queueMutex;
    bool m_anyActive = false;
};
