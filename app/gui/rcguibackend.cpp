#include "rcguibackend.h"
#include "settings/rcconfig.h"
#include "streaming/input/rcinputhandler.h"
#include "streaming/input/input.h"
#include "SDL_compat.h"

#include <QDebug>

RcGuiBackend::RcGuiBackend(QObject* parent)
    : QObject(parent)
    , m_ConfigManager(RcConfigManager::instance())
{
    m_MonitorTimer = new QTimer(this);
    m_MonitorTimer->setInterval(33);
    connect(m_MonitorTimer, &QTimer::timeout, this, &RcGuiBackend::onMonitorTimer);
}

RcGuiBackend::~RcGuiBackend()
{
    stopMonitoring();
}

QVariantList RcGuiBackend::buildDeviceListModel()
{
    QVariantList list;
    for (int i = 0; i < m_DeviceGuids.size(); i++) {
        QVariantMap item;
        item["guid"] = m_DeviceGuids[i];
        item["name"] = m_DeviceNames[i];
        list.append(item);
    }
    return list;
}

void RcGuiBackend::refreshDevices()
{
    m_DeviceGuids = m_ConfigManager->getAttachedJoysticks();
    m_DeviceNames.clear();

    for (const QString& guid : m_DeviceGuids) {
        QString name;
        RcDeviceConfig* dev = m_ConfigManager->getConfig(guid);
        if (dev && !dev->displayName.isEmpty()) {
            name = dev->displayName;
        }
        else {
            int numJoysticks = SDL_NumJoysticks();
            bool found = false;
            for (int i = 0; i < numJoysticks; i++) {
                char guidStr[33];
                SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(i),
                                          guidStr, sizeof(guidStr));
                if (QString(guidStr) == guid) {
                    const char* sdlName = SDL_JoystickNameForIndex(i);
                    name = sdlName ? QString::fromUtf8(sdlName) : QString("Joystick");
                    found = true;
                    break;
                }
            }
            if (!found) {
                name = guid.left(16) + "...";
            }
        }
        m_DeviceNames.append(name);
    }

    QMap<QString, RcDeviceConfig> allDevices = m_ConfigManager->allConfigs();
    for (auto it = allDevices.begin(); it != allDevices.end(); ++it) {
        if (!m_DeviceGuids.contains(it.key())) {
            m_DeviceGuids.append(it.key());
            m_DeviceNames.append(it->displayName.isEmpty() ?
                                 it.key().left(16) + "..." : it->displayName);
        }
    }

    emit deviceListChanged();

    if (!m_ActiveGuid.isEmpty() && !m_DeviceGuids.contains(m_ActiveGuid)) {
        m_ActiveGuid.clear();
        m_ConfigManager->setActiveGuid(QString());
        emit activeDeviceGuidChanged();
    }
}

void RcGuiBackend::startMonitoring(const QString& guid)
{
    stopMonitoring();

    if (guid.isEmpty()) return;

    m_ActiveGuid = guid;
    m_ConfigManager->setActiveGuid(guid);
    m_LastConnectedGuid = guid;
    m_ReconnectCount = 0;

    m_MonitorHandler = new RcInputHandler(nullptr);
    m_MonitorHandler->startMonitor(guid);

    m_MonitorTimer->start();
    emit activeDeviceGuidChanged();
}

void RcGuiBackend::stopMonitoring()
{
    m_MonitorTimer->stop();
    m_ReconnectCount = 0;

    if (m_MonitorHandler) {
        m_MonitorHandler->stopMonitor();
        delete m_MonitorHandler;
        m_MonitorHandler = nullptr;
    }

    SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
}

void RcGuiBackend::onMonitorTimer()
{
    if (m_MonitorHandler && m_MonitorHandler->isActive()) {
        SDL_Event event;
        while (SDL_PollEvent(&event)) {
            switch (event.type) {
            case SDL_JOYAXISMOTION:
                m_MonitorHandler->handleJoystickAxisEvent(&event.jaxis);
                break;
            case SDL_JOYBUTTONDOWN:
            case SDL_JOYBUTTONUP:
                m_MonitorHandler->handleJoystickButtonEvent(&event.jbutton);
                break;
            case SDL_JOYDEVICEREMOVED:
                m_MonitorHandler->handleJoystickRemoved(&event.jdevice);
                break;
            default:
                break;
            }
        }

        emit channelValuesChanged();
    }
    else if (!m_LastConnectedGuid.isEmpty()) {
        attemptReconnect();
    }
    else {
        m_MonitorTimer->stop();
    }
}

void RcGuiBackend::attemptReconnect()
{
    if (m_ReconnectCount >= MaxReconnectAttempts) {
        m_LastConnectedGuid.clear();
        m_MonitorTimer->stop();
        return;
    }

    m_ReconnectCount++;

    if (m_ReconnectCount % 30 == 1) {
        QStringList attached = m_ConfigManager->getAttachedJoysticks();
        if (attached.contains(m_LastConnectedGuid)) {
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                        "RcGuiBackend: Reconnected to %s after %d attempts",
                        qPrintable(m_LastConnectedGuid),
                        m_ReconnectCount);

            startMonitoring(m_LastConnectedGuid);

            int idx = m_DeviceGuids.indexOf(m_LastConnectedGuid);
            if (idx >= 0) {
                refreshDevices();
                emit activeDeviceGuidChanged();
            }
        }
    }
}

void RcGuiBackend::saveCurrentConfig()
{
    if (!m_ActiveGuid.isEmpty()) {
        m_ConfigManager->saveConfig(m_ActiveGuid);
    }
}

QVariantMap RcGuiBackend::getChannelConfig(int channelIndex)
{
    QVariantMap result;
    if (channelIndex < 0 || channelIndex >= 8) return result;

    RcDeviceConfig* dev = m_ConfigManager->getConfig(m_ActiveGuid);
    if (!dev) return result;

    auto& ch = dev->channels[channelIndex];
    result["axisIndex"] = ch.rawAxisIndex;
    result["buttonIndex"] = ch.rawButtonIndex;
    result["isSwitch"] = ch.isSwitch;
    result["inverted"] = ch.inverted;
    result["deadzone"] = (double)ch.deadzone;
    result["scale"] = (double)ch.scale;
    result["trim"] = (double)ch.trim;
    result["targetAnalog"] = (int)ch.targetAnalog;
    result["targetSwitchUp"] = (int)ch.targetSwitchUp;
    result["targetSwitchDown"] = (int)ch.targetSwitchDown;
    result["switchThresholdHigh"] = (double)ch.switchThresholdHigh;
    result["switchThresholdLow"] = (double)ch.switchThresholdLow;

    return result;
}

void RcGuiBackend::setChannelConfig(int channelIndex, QVariantMap cfg)
{
    if (channelIndex < 0 || channelIndex >= 8) return;

    RcDeviceConfig* dev = m_ConfigManager->getConfig(m_ActiveGuid);
    if (!dev) {
        dev = m_ConfigManager->getOrCreateConfig(m_ActiveGuid, "RC Joystick");
    }

    auto& ch = dev->channels[channelIndex];
    if (cfg.contains("axisIndex")) ch.rawAxisIndex = (int8_t)cfg["axisIndex"].toInt();
    if (cfg.contains("buttonIndex")) ch.rawButtonIndex = (int8_t)cfg["buttonIndex"].toInt();
    if (cfg.contains("isSwitch")) ch.isSwitch = cfg["isSwitch"].toBool();
    if (cfg.contains("inverted")) ch.inverted = cfg["inverted"].toBool();
    if (cfg.contains("deadzone")) ch.deadzone = (float)cfg["deadzone"].toDouble();
    if (cfg.contains("scale")) ch.scale = (float)cfg["scale"].toDouble();
    if (cfg.contains("trim")) ch.trim = (float)cfg["trim"].toDouble();
    if (cfg.contains("targetAnalog")) ch.targetAnalog = (RcChannelTarget)cfg["targetAnalog"].toInt();
    if (cfg.contains("targetSwitchUp")) ch.targetSwitchUp = (RcChannelTarget)cfg["targetSwitchUp"].toInt();
    if (cfg.contains("targetSwitchDown")) ch.targetSwitchDown = (RcChannelTarget)cfg["targetSwitchDown"].toInt();
    if (cfg.contains("switchThresholdHigh")) ch.switchThresholdHigh = (float)cfg["switchThresholdHigh"].toDouble();
    if (cfg.contains("switchThresholdLow")) ch.switchThresholdLow = (float)cfg["switchThresholdLow"].toDouble();

    if (m_MonitorHandler && m_MonitorHandler->activeConfig()) {
        m_MonitorHandler->applyConfig(*dev);
        m_MonitorHandler->recalibrateAll();
    }

    emit configUpdated(channelIndex);
}

void RcGuiBackend::resetToDefault()
{
    if (!m_ActiveGuid.isEmpty()) {
        m_ConfigManager->resetToDefault(m_ActiveGuid);

        if (m_MonitorHandler && m_MonitorHandler->activeConfig()) {
            RcDeviceConfig* dev = m_ConfigManager->getConfig(m_ActiveGuid);
            if (dev) {
                m_MonitorHandler->applyConfig(*dev);
                m_MonitorHandler->recalibrateAll();
            }
        }

        emit configUpdated(-1);
    }
}

QStringList RcGuiBackend::getAllDeviceGuids()
{
    return m_DeviceGuids;
}

QString RcGuiBackend::getDeviceName(const QString& guid)
{
    RcDeviceConfig* dev = m_ConfigManager->getConfig(guid);
    if (dev && !dev->displayName.isEmpty()) {
        return dev->displayName;
    }
    int idx = m_DeviceGuids.indexOf(guid);
    if (idx >= 0 && idx < m_DeviceNames.size()) {
        return m_DeviceNames[idx];
    }
    return guid.left(16) + "...";
}

QVariantList RcGuiBackend::deviceListModel() const
{
    QVariantList list;
    for (int i = 0; i < m_DeviceGuids.size(); i++) {
        QVariantMap item;
        item["guid"] = m_DeviceGuids[i];
        item["name"] = m_DeviceNames[i];
        list.append(item);
    }
    return list;
}

QString RcGuiBackend::activeDeviceGuid() const
{
    return m_ActiveGuid;
}

void RcGuiBackend::setActiveDeviceGuid(const QString& guid)
{
    if (m_ActiveGuid != guid) {
        startMonitoring(guid);
    }
}

QString RcGuiBackend::activeDeviceName() const
{
    if (m_ActiveGuid.isEmpty()) return QString();
    RcDeviceConfig* dev = m_ConfigManager->getConfig(m_ActiveGuid);
    if (dev && !dev->displayName.isEmpty()) return dev->displayName;
    int idx = m_DeviceGuids.indexOf(m_ActiveGuid);
    if (idx >= 0 && idx < m_DeviceNames.size()) return m_DeviceNames[idx];
    return m_ActiveGuid.left(16) + "...";
}

int RcGuiBackend::activeDeviceIndex() const
{
    return m_DeviceGuids.indexOf(m_ActiveGuid);
}

void RcGuiBackend::setActiveDeviceIndex(int index)
{
    if (index >= 0 && index < m_DeviceGuids.size()) {
        startMonitoring(m_DeviceGuids[index]);
    }
}

QVariantList RcGuiBackend::channelRawValues() const
{
    QVariantList list;
    if (m_MonitorHandler) {
        for (int i = 0; i < 8; i++) {
            list.append(m_MonitorHandler->rawValue(i));
        }
    }
    else {
        for (int i = 0; i < 8; i++) {
            list.append(0.0f);
        }
    }
    return list;
}

QVariantList RcGuiBackend::channelMappedValues() const
{
    QVariantList list;
    if (m_MonitorHandler) {
        for (int i = 0; i < 8; i++) {
            list.append(m_MonitorHandler->mappedValue(i));
        }
    }
    else {
        for (int i = 0; i < 8; i++) {
            list.append(0.0f);
        }
    }
    return list;
}
