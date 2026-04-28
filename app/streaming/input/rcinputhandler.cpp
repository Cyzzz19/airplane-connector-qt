#include "rcinputhandler.h"
#include "streaming/input/input.h"

#include <Limelight.h>
#include <QtMath>
#include <QString>

RcInputHandler::RcInputHandler(SdlInputHandler* owner)
    : m_Owner(owner)
    , m_ConfigManager(RcConfigManager::instance())
{
    for (int i = 0; i < 8; i++) {
        m_RawValues[i] = 0.0f;
        m_MappedValues[i] = 0.0f;
    }
    SDL_memset(m_ButtonStates, 0, sizeof(m_ButtonStates));
}

RcInputHandler::~RcInputHandler()
{
    shutdown();
}

bool RcInputHandler::initialize(const QString& targetGuid)
{
    if (targetGuid.isEmpty()) {
        return false;
    }

    SDL_Joystick* joy = nullptr;
    int numJoysticks = SDL_NumJoysticks();
    int joystickIndex = -1;

    for (int i = 0; i < numJoysticks; i++) {
        char guidStr[33];
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(i),
                                  guidStr, sizeof(guidStr));
        if (QString(guidStr) == targetGuid) {
            joystickIndex = i;
            break;
        }
    }

    if (joystickIndex < 0) {
        SDL_LogWarn(SDL_LOG_CATEGORY_APPLICATION,
                    "RcInputHandler: Device %s not found",
                    qPrintable(targetGuid));
        return false;
    }

    joy = SDL_JoystickOpen(joystickIndex);
    if (!joy) {
        SDL_LogError(SDL_LOG_CATEGORY_APPLICATION,
                     "RcInputHandler: Failed to open joystick: %s",
                     SDL_GetError());
        return false;
    }

    m_Joystick = joy;
    m_InstanceId = SDL_JoystickInstanceID(joy);
    m_DeviceOpen = true;

    const char* name = SDL_JoystickName(joy);
    m_ActiveConfig = m_ConfigManager->getOrCreateConfig(targetGuid,
                                                         name ? QString::fromUtf8(name) : QString("RC Joystick"));

    if (!m_MonitorMode) {
        m_GamepadSlot = allocateGamepadSlot();
    }

    int numAxes = SDL_JoystickNumAxes(joy);
    int numButtons = SDL_JoystickNumButtons(joy);

    SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "RcInputHandler: Opened joystick '%s' (GUID: %s) with %d axes, %d buttons%s",
                name ? name : "Unknown",
                qPrintable(targetGuid),
                numAxes,
                numButtons,
                m_MonitorMode ? " [monitor]" : "");

    return true;
}

void RcInputHandler::shutdown()
{
    if (!m_MonitorMode) {
        releaseGamepadSlot();
    }
    closeDevice();
}

void RcInputHandler::openDevice(const QString& guid)
{
    initialize(guid);
}

void RcInputHandler::closeDevice()
{
    if (m_Joystick) {
        SDL_JoystickClose(m_Joystick);
        m_Joystick = nullptr;
        m_InstanceId = -1;
        m_DeviceOpen = false;
    }

    for (int i = 0; i < 8; i++) {
        m_RawValues[i] = 0.0f;
        m_MappedValues[i] = 0.0f;
    }
    SDL_memset(m_ButtonStates, 0, sizeof(m_ButtonStates));
}

void RcInputHandler::handleJoystickAxisEvent(SDL_JoyAxisEvent* event)
{
    if (!m_Joystick || event->which != m_InstanceId) {
        return;
    }

    int axis = event->axis;

    if (axis >= 8) {
        return;
    }

    float raw = qBound(-32768, event->value, 32767) / 32768.0f;
    m_RawValues[axis] = raw;

    if (m_ActiveConfig) {
        float calibrated = calibrateAxis(raw, m_ActiveConfig->channels[axis]);
        m_MappedValues[axis] = calibrated;

        if (!m_MonitorMode) {
            auto& ch = m_ActiveConfig->channels[axis];
            if (ch.isSwitch) {
                updateSwitchChannel(axis, calibrated);
            }
        }
    }
    else {
        m_MappedValues[axis] = raw;
    }

    SDL_Event nextEvent;
    SDL_JoyAxisEvent* nextAxis;

    for (;;) {
        if (SDL_PeepEvents(&nextEvent, 1, SDL_PEEKEVENT,
                           SDL_JOYAXISMOTION, SDL_JOYAXISMOTION) <= 0) {
            break;
        }

        nextAxis = &nextEvent.jaxis;
        if (nextAxis->which != m_InstanceId) {
            break;
        }

        SDL_PeepEvents(&nextEvent, 1, SDL_GETEVENT,
                       SDL_JOYAXISMOTION, SDL_JOYAXISMOTION);

        axis = nextAxis->axis;
        if (axis >= 8) {
            continue;
        }

        raw = qBound(-32768, nextAxis->value, 32767) / 32768.0f;
        m_RawValues[axis] = raw;

        if (m_ActiveConfig) {
            float calibrated = calibrateAxis(raw, m_ActiveConfig->channels[axis]);
            m_MappedValues[axis] = calibrated;

            if (!m_MonitorMode) {
                auto& ch = m_ActiveConfig->channels[axis];
                if (ch.isSwitch) {
                    updateSwitchChannel(axis, calibrated);
                }
            }
        }
        else {
            m_MappedValues[axis] = raw;
        }
    }

    if (!m_MonitorMode) {
        static int rcAxisDbgCount = 0;
        if (++rcAxisDbgCount % 30 == 0) {
            SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                "RC DBG: axis refresh #%d raw=[%.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f] mapped=[%.2f %.2f %.2f %.2f %.2f %.2f %.2f %.2f]",
                rcAxisDbgCount,
                m_RawValues[0], m_RawValues[1], m_RawValues[2], m_RawValues[3],
                m_RawValues[4], m_RawValues[5], m_RawValues[6], m_RawValues[7],
                m_MappedValues[0], m_MappedValues[1], m_MappedValues[2], m_MappedValues[3],
                m_MappedValues[4], m_MappedValues[5], m_MappedValues[6], m_MappedValues[7]);
        }
        syncToGamepad();
    }
}

void RcInputHandler::handleJoystickButtonEvent(SDL_JoyButtonEvent* event)
{
    if (!m_Joystick || event->which != m_InstanceId) {
        return;
    }

    int btnIndex = event->button;
    if (btnIndex < 32) {
        m_ButtonStates[btnIndex] = (event->state == SDL_PRESSED);
    }

    if (m_MonitorMode || !m_ActiveConfig) {
        return;
    }

    GamepadState* state = targetState();
    if (!state) return;

    for (int ch = 0; ch < 8; ch++) {
        auto& cfg = m_ActiveConfig->channels[ch];
        if (!cfg.isSwitch || cfg.rawButtonIndex != btnIndex) {
            continue;
        }

        int upFlag = rcTargetToLimelightFlag(cfg.targetSwitchUp);
        int downFlag = rcTargetToLimelightFlag(cfg.targetSwitchDown);

        if (event->state == SDL_PRESSED) {
            state->buttons |= upFlag;
            state->buttons &= ~downFlag;
        }
        else {
            state->buttons &= ~(upFlag | downFlag);
        }

        m_Owner->sendUpdatedGamepadState(state);
        break;
    }
}

void RcInputHandler::updateSwitchChannel(int ch, float calibrated)
{
    if (!m_ActiveConfig) return;

    GamepadState* state = targetState();
    if (!state) return;

    auto& cfg = m_ActiveConfig->channels[ch];
    if (!cfg.isSwitch) return;

    int upFlag = rcTargetToLimelightFlag(cfg.targetSwitchUp);
    int downFlag = rcTargetToLimelightFlag(cfg.targetSwitchDown);

    if (calibrated > cfg.switchThresholdHigh) {
        state->buttons |= upFlag;
        state->buttons &= ~downFlag;
    }
    else if (calibrated < cfg.switchThresholdLow) {
        state->buttons |= downFlag;
        state->buttons &= ~upFlag;
    }
    else {
        state->buttons &= ~(upFlag | downFlag);
    }
}

void RcInputHandler::syncToGamepad()
{
    if (!m_ActiveConfig) return;

    GamepadState* state = targetState();
    if (!state) return;

    for (int ch = 0; ch < 8; ch++) {
        auto& cfg = m_ActiveConfig->channels[ch];
        if (cfg.isSwitch) continue;

        float raw = m_RawValues[ch];
        float calibrated = calibrateAxis(raw, cfg);
        m_MappedValues[ch] = calibrated;

        switch (cfg.targetAnalog) {
        case RcChannelTarget::LS_X:
            state->lsX = (short)(calibrated * 32767.0f);
            break;
        case RcChannelTarget::LS_Y:
            state->lsY = (short)(-calibrated * 32767.0f);
            break;
        case RcChannelTarget::RS_X:
            state->rsX = (short)(calibrated * 32767.0f);
            break;
        case RcChannelTarget::RS_Y:
            state->rsY = (short)(-calibrated * 32767.0f);
            break;
        case RcChannelTarget::LT:
            state->lt = (unsigned char)((calibrated * 0.5f + 0.5f) * 255.0f);
            break;
        case RcChannelTarget::RT:
            state->rt = (unsigned char)((calibrated * 0.5f + 0.5f) * 255.0f);
            break;
        default:
            break;
        }
    }

    static int rcSyncDbgCount = 0;
    if (++rcSyncDbgCount % 30 == 0) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
            "RC DBG: syncToGamepad #%d slot=%d LS=(%d,%d) RS=(%d,%d) LT=%u RT=%u btns=0x%X",
            rcSyncDbgCount, m_GamepadSlot,
            (int)state->lsX, (int)state->lsY,
            (int)state->rsX, (int)state->rsY,
            (unsigned)state->lt, (unsigned)state->rt,
            state->buttons);
    }

    m_Owner->sendUpdatedGamepadState(state);
}

float RcInputHandler::calibrateAxis(float raw, const RcChannelConfig& cfg)
{
    float dead = raw;

    float absVal = qAbs(raw);
    if (absVal <= cfg.deadzone) {
        dead = 0.0f;
    }
    else {
        dead = absVal - cfg.deadzone;
        dead /= (1.0f - cfg.deadzone);
        dead = qBound(-1.0f, dead * (raw > 0 ? 1.0f : -1.0f), 1.0f);
    }

    float scaled = dead * cfg.scale;
    float trimmed = scaled + cfg.trim;
    float result = qBound(-1.0f, trimmed, 1.0f);

    if (cfg.inverted) {
        result = -result;
    }

    return result;
}

GamepadState* RcInputHandler::targetState()
{
    if (m_GamepadSlot < 0 || !m_Owner) {
        return nullptr;
    }
    return &m_Owner->m_GamepadState[m_GamepadSlot];
}

int RcInputHandler::allocateGamepadSlot()
{
    if (!m_Owner) return -1;
    for (int i = 0; i < 16; i++) {
        if (m_Owner->m_GamepadState[i].controller == nullptr &&
            m_Owner->m_GamepadState[i].jsId == 0) {
            m_Owner->m_GamepadState[i].index = 0;
            m_Owner->m_GamepadMask |= (1 << i);
            return i;
        }
    }
    return 0;
}

void RcInputHandler::releaseGamepadSlot()
{
    if (!m_Owner || m_GamepadSlot < 0) return;

    GamepadState* state = targetState();
    if (state) {
        LiSendMultiControllerEvent(state->index, m_Owner->m_GamepadMask,
                                   0, 0, 0, 0, 0, 0, 0);
        SDL_memset(state, 0, sizeof(*state));
    }

    m_Owner->m_GamepadMask &= ~(1 << m_GamepadSlot);
    m_GamepadSlot = -1;
}

void RcInputHandler::handleJoystickAdded(SDL_JoyDeviceEvent* event)
{
    SDL_assert(event->type == SDL_JOYDEVICEADDED);

    if (!SDL_IsGameController(event->which)) {
        char guidStr[33];
        SDL_JoystickGetGUIDString(SDL_JoystickGetDeviceGUID(event->which),
                                  guidStr, sizeof(guidStr));
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "RcInputHandler: Joystick added: %s",
                    guidStr);
    }
}

void RcInputHandler::handleJoystickRemoved(SDL_JoyDeviceEvent* event)
{
    if (m_Joystick && m_InstanceId == event->which) {
        SDL_LogInfo(SDL_LOG_CATEGORY_APPLICATION,
                    "RcInputHandler: Active RC device removed");
        shutdown();
    }
}

void RcInputHandler::startMonitor(const QString& guid)
{
    m_MonitorMode = true;
    initialize(guid);
}

void RcInputHandler::stopMonitor()
{
    shutdown();
    m_MonitorMode = false;
}

float RcInputHandler::rawValue(int channel) const
{
    if (channel < 0 || channel >= 8) return 0.0f;

    if (m_ActiveConfig && m_ActiveConfig->channels[channel].isSwitch) {
        int btn = m_ActiveConfig->channels[channel].rawButtonIndex;
        if (btn >= 0 && btn < 32 && m_ButtonStates[btn]) {
            return 1.0f;
        }
        return 0.0f;
    }

    return m_RawValues[channel];
}

float RcInputHandler::mappedValue(int channel) const
{
    if (channel < 0 || channel >= 8) return 0.0f;

    if (m_ActiveConfig && m_ActiveConfig->channels[channel].isSwitch) {
        int btn = m_ActiveConfig->channels[channel].rawButtonIndex;
        if (btn >= 0 && btn < 32 && m_ButtonStates[btn]) {
            return 1.0f;
        }
        return 0.0f;
    }

    return m_MappedValues[channel];
}

RcDeviceConfig* RcInputHandler::activeConfig()
{
    return m_ActiveConfig;
}

void RcInputHandler::applyConfig(const RcDeviceConfig& config)
{
    if (m_ActiveConfig) {
        *m_ActiveConfig = config;
    }
}

void RcInputHandler::recalibrateAll()
{
    if (!m_ActiveConfig) return;

    for (int ch = 0; ch < 8; ch++) {
        float calibrated = calibrateAxis(m_RawValues[ch], m_ActiveConfig->channels[ch]);
        m_MappedValues[ch] = calibrated;
    }
}

bool RcInputHandler::isActive() const
{
    return m_DeviceOpen && m_Joystick != nullptr;
}
