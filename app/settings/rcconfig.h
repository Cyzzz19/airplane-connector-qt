#pragma once

#include <QString>
#include <QMap>
#include <QVector>
#include <QSettings>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <cstdint>

enum class RcChannelTarget : uint8_t {
    LS_X = 0,
    LS_Y = 1,
    RS_X = 2,
    RS_Y = 3,
    LT   = 4,
    RT   = 5,

    SW_UP_A      = 10,
    SW_UP_B      = 11,
    SW_UP_X      = 12,
    SW_UP_Y      = 13,
    SW_UP_LB     = 14,
    SW_UP_RB     = 15,
    SW_UP_BACK   = 16,
    SW_UP_START  = 17,
    SW_UP_LS     = 18,
    SW_UP_RS     = 19,
    SW_UP_DPAD_U = 20,
    SW_UP_DPAD_D = 21,
    SW_UP_DPAD_L = 22,
    SW_UP_DPAD_R = 23,

    SW_DOWN_A      = 30,
    SW_DOWN_B      = 31,
    SW_DOWN_X      = 32,
    SW_DOWN_Y      = 33,
    SW_DOWN_LB     = 34,
    SW_DOWN_RB     = 35,
    SW_DOWN_BACK   = 36,
    SW_DOWN_START  = 37,
    SW_DOWN_LS     = 38,
    SW_DOWN_RS     = 39,
    SW_DOWN_DPAD_U = 40,
    SW_DOWN_DPAD_D = 41,
    SW_DOWN_DPAD_L = 42,
    SW_DOWN_DPAD_R = 43,

    NONE = 255
};

struct RcChannelConfig {
    int8_t  rawAxisIndex = -1;
    int8_t  rawButtonIndex = -1;
    bool    isSwitch = false;

    bool    inverted = false;
    float   deadzone = 0.02f;
    float   scale = 1.0f;
    float   trim = 0.0f;

    RcChannelTarget targetAnalog = RcChannelTarget::NONE;
    RcChannelTarget targetSwitchUp = RcChannelTarget::NONE;
    RcChannelTarget targetSwitchDown = RcChannelTarget::NONE;

    float   switchThresholdHigh = 0.50f;
    float   switchThresholdLow  = -0.50f;
};

struct RcDeviceConfig {
    QString         deviceGuid;
    QString         displayName;
    RcChannelConfig channels[8];
    int             stickMode = 2;
    bool            enabled = true;
};

class RcConfigManager
{
public:
    static RcConfigManager* instance();

    QStringList getAttachedJoysticks();

    RcDeviceConfig* getOrCreateConfig(const QString& guid,
                                       const QString& defaultName);
    RcDeviceConfig* getConfig(const QString& guid);
    void saveConfig(const QString& guid);
    void resetToDefault(const QString& guid);
    void deleteConfig(const QString& guid);

    QString activeGuid() const;
    void setActiveGuid(const QString& guid);

    void loadAll();
    void saveAll();

    const QMap<QString, RcDeviceConfig>& allConfigs() const;

private:
    RcConfigManager() = default;

    RcDeviceConfig createDefault(const QString& guid,
                                  const QString& name);

    QMap<QString, RcDeviceConfig> m_Devices;
    QString m_ActiveGuid;
    bool m_Loaded = false;
};

int rcTargetToLimelightFlag(RcChannelTarget target);
