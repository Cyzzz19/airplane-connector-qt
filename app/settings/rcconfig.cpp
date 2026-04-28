#include "rcconfig.h"
#include "SDL_compat.h"
#include <Limelight.h>

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>

#define RC_CONFIG_KEY "rcConfig"

static RcConfigManager* s_RcConfigManager = nullptr;

RcConfigManager* RcConfigManager::instance()
{
    if (!s_RcConfigManager) {
        s_RcConfigManager = new RcConfigManager();
        s_RcConfigManager->loadAll();
    }
    return s_RcConfigManager;
}

int rcTargetToLimelightFlag(RcChannelTarget target)
{
    switch (target) {
    case RcChannelTarget::SW_UP_A:      case RcChannelTarget::SW_DOWN_A:      return A_FLAG;
    case RcChannelTarget::SW_UP_B:      case RcChannelTarget::SW_DOWN_B:      return B_FLAG;
    case RcChannelTarget::SW_UP_X:      case RcChannelTarget::SW_DOWN_X:      return X_FLAG;
    case RcChannelTarget::SW_UP_Y:      case RcChannelTarget::SW_DOWN_Y:      return Y_FLAG;
    case RcChannelTarget::SW_UP_LB:     case RcChannelTarget::SW_DOWN_LB:     return LB_FLAG;
    case RcChannelTarget::SW_UP_RB:     case RcChannelTarget::SW_DOWN_RB:     return RB_FLAG;
    case RcChannelTarget::SW_UP_BACK:   case RcChannelTarget::SW_DOWN_BACK:   return BACK_FLAG;
    case RcChannelTarget::SW_UP_START:  case RcChannelTarget::SW_DOWN_START:  return PLAY_FLAG;
    case RcChannelTarget::SW_UP_LS:     case RcChannelTarget::SW_DOWN_LS:     return LS_CLK_FLAG;
    case RcChannelTarget::SW_UP_RS:     case RcChannelTarget::SW_DOWN_RS:     return RS_CLK_FLAG;
    case RcChannelTarget::SW_UP_DPAD_U: case RcChannelTarget::SW_DOWN_DPAD_U: return UP_FLAG;
    case RcChannelTarget::SW_UP_DPAD_D: case RcChannelTarget::SW_DOWN_DPAD_D: return DOWN_FLAG;
    case RcChannelTarget::SW_UP_DPAD_L: case RcChannelTarget::SW_DOWN_DPAD_L: return LEFT_FLAG;
    case RcChannelTarget::SW_UP_DPAD_R: case RcChannelTarget::SW_DOWN_DPAD_R: return RIGHT_FLAG;
    default: return 0;
    }
}

static QJsonObject channelToJson(const RcChannelConfig& ch)
{
    QJsonObject obj;
    obj["axisIndex"] = ch.rawAxisIndex;
    obj["buttonIndex"] = ch.rawButtonIndex;
    obj["isSwitch"] = ch.isSwitch;
    obj["inverted"] = ch.inverted;
    obj["deadzone"] = (double)ch.deadzone;
    obj["scale"] = (double)ch.scale;
    obj["trim"] = (double)ch.trim;
    obj["targetAnalog"] = (int)ch.targetAnalog;
    obj["targetSwitchUp"] = (int)ch.targetSwitchUp;
    obj["targetSwitchDown"] = (int)ch.targetSwitchDown;
    obj["switchThresholdHigh"] = (double)ch.switchThresholdHigh;
    obj["switchThresholdLow"] = (double)ch.switchThresholdLow;
    return obj;
}

static RcChannelConfig channelFromJson(const QJsonObject& obj)
{
    RcChannelConfig ch;
    ch.rawAxisIndex = (int8_t)obj["axisIndex"].toInt(-1);
    ch.rawButtonIndex = (int8_t)obj["buttonIndex"].toInt(-1);
    ch.isSwitch = obj["isSwitch"].toBool(false);
    ch.inverted = obj["inverted"].toBool(false);
    ch.deadzone = (float)obj["deadzone"].toDouble(0.02);
    ch.scale = (float)obj["scale"].toDouble(1.0);
    ch.trim = (float)obj["trim"].toDouble(0.0);
    ch.targetAnalog = (RcChannelTarget)obj["targetAnalog"].toInt((int)RcChannelTarget::NONE);
    ch.targetSwitchUp = (RcChannelTarget)obj["targetSwitchUp"].toInt((int)RcChannelTarget::NONE);
    ch.targetSwitchDown = (RcChannelTarget)obj["targetSwitchDown"].toInt((int)RcChannelTarget::NONE);
    ch.switchThresholdHigh = (float)obj["switchThresholdHigh"].toDouble(0.50);
    ch.switchThresholdLow = (float)obj["switchThresholdLow"].toDouble(-0.50);
    return ch;
}

static QJsonObject deviceToJson(const RcDeviceConfig& dev)
{
    QJsonObject obj;
    obj["guid"] = dev.deviceGuid;
    obj["name"] = dev.displayName;
    obj["stickMode"] = dev.stickMode;
    obj["enabled"] = dev.enabled;

    QJsonArray chArray;
    for (int i = 0; i < 8; i++) {
        chArray.append(channelToJson(dev.channels[i]));
    }
    obj["channels"] = chArray;
    return obj;
}

static RcDeviceConfig deviceFromJson(const QJsonObject& obj)
{
    RcDeviceConfig dev;
    dev.deviceGuid = obj["guid"].toString();
    dev.displayName = obj["name"].toString();
    dev.stickMode = obj["stickMode"].toInt(2);
    dev.enabled = obj["enabled"].toBool(true);

    QJsonArray chArray = obj["channels"].toArray();
    for (int i = 0; i < 8 && i < chArray.size(); i++) {
        dev.channels[i] = channelFromJson(chArray[i].toObject());
    }
    return dev;
}

void RcConfigManager::loadAll()
{
    if (m_Loaded) return;
    m_Loaded = true;

    QSettings settings;
    QString jsonStr = settings.value(RC_CONFIG_KEY).toString();
    if (jsonStr.isEmpty()) return;

    QJsonDocument doc = QJsonDocument::fromJson(jsonStr.toUtf8());
    if (!doc.isObject()) return;

    QJsonObject root = doc.object();
    m_ActiveGuid = root["activeGuid"].toString();

    QJsonObject devicesObj = root["devices"].toObject();
    for (auto it = devicesObj.begin(); it != devicesObj.end(); ++it) {
        m_Devices[it.key()] = deviceFromJson(it.value().toObject());
    }
}

void RcConfigManager::saveAll()
{
    QJsonObject root;
    root["version"] = 1;
    root["activeGuid"] = m_ActiveGuid;

    QJsonObject devicesObj;
    for (auto it = m_Devices.begin(); it != m_Devices.end(); ++it) {
        devicesObj[it.key()] = deviceToJson(it.value());
    }
    root["devices"] = devicesObj;

    QJsonDocument doc(root);
    QSettings settings;
    settings.setValue(RC_CONFIG_KEY, QString::fromUtf8(doc.toJson(QJsonDocument::Compact)));
}

RcDeviceConfig RcConfigManager::createDefault(const QString& guid,
                                                const QString& name)
{
    RcDeviceConfig dev;
    dev.deviceGuid = guid;
    dev.displayName = name;
    dev.stickMode = 2;

    for (int i = 0; i < 8; i++) {
        dev.channels[i].isSwitch = (i >= 4);
        if (i >= 4) {
            dev.channels[i].rawAxisIndex = -1;
            dev.channels[i].rawButtonIndex = (int8_t)(i - 4);
        } else {
            dev.channels[i].rawAxisIndex = (int8_t)i;
            dev.channels[i].rawButtonIndex = -1;
        }
    }

    dev.channels[0].targetAnalog = RcChannelTarget::RS_X;
    dev.channels[1].targetAnalog = RcChannelTarget::LS_Y;
    dev.channels[1].inverted = true;
    dev.channels[2].targetAnalog = RcChannelTarget::LS_X;
    dev.channels[2].inverted = true;
    dev.channels[3].targetAnalog = RcChannelTarget::RS_Y;

    dev.channels[4].isSwitch = true;
    dev.channels[4].targetSwitchUp = RcChannelTarget::SW_UP_A;
    dev.channels[4].targetSwitchDown = RcChannelTarget::SW_DOWN_B;

    dev.channels[5].isSwitch = true;
    dev.channels[5].targetSwitchUp = RcChannelTarget::SW_UP_X;
    dev.channels[5].targetSwitchDown = RcChannelTarget::SW_DOWN_Y;

    dev.channels[6].isSwitch = true;
    dev.channels[6].targetSwitchUp = RcChannelTarget::SW_UP_LB;
    dev.channels[6].targetSwitchDown = RcChannelTarget::SW_DOWN_RB;

    dev.channels[7].isSwitch = true;
    dev.channels[7].targetSwitchUp = RcChannelTarget::SW_UP_START;
    dev.channels[7].targetSwitchDown = RcChannelTarget::SW_DOWN_BACK;

    return dev;
}

RcDeviceConfig* RcConfigManager::getOrCreateConfig(const QString& guid,
                                                     const QString& defaultName)
{
    auto it = m_Devices.find(guid);
    if (it != m_Devices.end()) {
        return &it.value();
    }

    RcDeviceConfig dev = createDefault(guid, defaultName);
    m_Devices[guid] = dev;
    saveAll();
    return &m_Devices[guid];
}

RcDeviceConfig* RcConfigManager::getConfig(const QString& guid)
{
    auto it = m_Devices.find(guid);
    if (it != m_Devices.end()) {
        return &it.value();
    }
    return nullptr;
}

void RcConfigManager::saveConfig(const QString& guid)
{
    saveAll();
}

void RcConfigManager::resetToDefault(const QString& guid)
{
    auto it = m_Devices.find(guid);
    QString name = (it != m_Devices.end()) ? it->displayName : "RC Joystick";
    m_Devices[guid] = createDefault(guid, name);
    saveAll();
}

void RcConfigManager::deleteConfig(const QString& guid)
{
    m_Devices.remove(guid);
    if (m_ActiveGuid == guid) {
        m_ActiveGuid.clear();
    }
    saveAll();
}

QString RcConfigManager::activeGuid() const
{
    return m_ActiveGuid;
}

void RcConfigManager::setActiveGuid(const QString& guid)
{
    m_ActiveGuid = guid;
    saveAll();
}

QStringList RcConfigManager::getAttachedJoysticks()
{
    QStringList result;

    if (SDL_InitSubSystem(SDL_INIT_JOYSTICK) != 0) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "RcConfigManager: SDL_InitSubSystem(SDL_INIT_JOYSTICK) failed: %s",
                    SDL_GetError());
        return result;
    }

    int numJoysticks = SDL_NumJoysticks();
    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "RcConfigManager: Found %d total joystick(s)",
                numJoysticks);

    for (int i = 0; i < numJoysticks; i++) {
        char guidStr[33];
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(i),
                                  guidStr, sizeof(guidStr));
        const char* name = SDL_JoystickNameForIndex(i);
        bool isGC = SDL_IsGameController(i);

        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "RcConfigManager: Joystick %d: '%s' GUID=%s isGameController=%d",
                    i,
                    name ? name : "Unknown",
                    guidStr,
                    isGC ? 1 : 0);

        result.append(QString(guidStr));
    }

    return result;
}

const QMap<QString, RcDeviceConfig>& RcConfigManager::allConfigs() const
{
    return m_Devices;
}
