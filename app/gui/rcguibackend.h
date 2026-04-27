#pragma once

#include <QObject>
#include <QTimer>
#include <QStringList>
#include <QVariantMap>
#include <QVariantList>
#include <QVector>

class RcInputHandler;
class RcConfigManager;
struct RcDeviceConfig;

class RcGuiBackend : public QObject
{
    Q_OBJECT

    Q_PROPERTY(QVariantList deviceListModel
               READ deviceListModel NOTIFY deviceListChanged)

    Q_PROPERTY(QString activeDeviceGuid
               READ activeDeviceGuid WRITE setActiveDeviceGuid
               NOTIFY activeDeviceGuidChanged)

    Q_PROPERTY(QVariantList channelRawValues
               READ channelRawValues NOTIFY channelValuesChanged)

    Q_PROPERTY(QVariantList channelMappedValues
               READ channelMappedValues NOTIFY channelValuesChanged)

    Q_PROPERTY(QString activeDeviceName
               READ activeDeviceName NOTIFY activeDeviceGuidChanged)

    Q_PROPERTY(int activeDeviceIndex
               READ activeDeviceIndex WRITE setActiveDeviceIndex
               NOTIFY activeDeviceGuidChanged)

public:
    explicit RcGuiBackend(QObject* parent = nullptr);
    ~RcGuiBackend();

    Q_INVOKABLE void refreshDevices();
    Q_INVOKABLE void startMonitoring(const QString& guid);
    Q_INVOKABLE void stopMonitoring();
    Q_INVOKABLE void saveCurrentConfig();

    Q_INVOKABLE QVariantMap getChannelConfig(int channelIndex);
    Q_INVOKABLE void setChannelConfig(int channelIndex, QVariantMap cfg);

    Q_INVOKABLE void resetToDefault();
    Q_INVOKABLE QStringList getAllDeviceGuids();
    Q_INVOKABLE QString getDeviceName(const QString& guid);

    QVariantList deviceListModel() const;
    QString activeDeviceGuid() const;
    void setActiveDeviceGuid(const QString& guid);
    QString activeDeviceName() const;
    QVariantList channelRawValues() const;
    QVariantList channelMappedValues() const;
    int activeDeviceIndex() const;
    void setActiveDeviceIndex(int index);

signals:
    void deviceListChanged();
    void activeDeviceGuidChanged();
    void channelValuesChanged();
    void configUpdated(int channelIndex);

private slots:
    void onMonitorTimer();

private:
    void attemptReconnect();
    QVariantList buildDeviceListModel();

    RcConfigManager*    m_ConfigManager;
    RcInputHandler*     m_MonitorHandler = nullptr;
    QTimer*             m_MonitorTimer = nullptr;
    QStringList         m_DeviceGuids;
    QStringList         m_DeviceNames;
    QString             m_ActiveGuid;
    QString             m_LastConnectedGuid;

    enum { MaxReconnectAttempts = 3000 };
    int                 m_ReconnectCount = 0;
};
