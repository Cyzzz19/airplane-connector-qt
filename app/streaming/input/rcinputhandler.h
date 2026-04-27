#pragma once

#include "settings/rcconfig.h"
#include "SDL_compat.h"

struct GamepadState;
class SdlInputHandler;

class RcInputHandler
{
public:
    explicit RcInputHandler(SdlInputHandler* owner);
    ~RcInputHandler();

    bool initialize(const QString& targetGuid);
    void shutdown();

    void handleJoystickAxisEvent(SDL_JoyAxisEvent* event);
    void handleJoystickButtonEvent(SDL_JoyButtonEvent* event);
    void handleJoystickAdded(SDL_JoyDeviceEvent* event);
    void handleJoystickRemoved(SDL_JoyDeviceEvent* event);

    void startMonitor(const QString& guid);
    void stopMonitor();
    float rawValue(int channel) const;
    float mappedValue(int channel) const;

    RcDeviceConfig* activeConfig();
    void applyConfig(const RcDeviceConfig& config);
    void recalibrateAll();
    bool isActive() const;

    static float calibrateAxis(float raw, const RcChannelConfig& cfg);

private:
    void openDevice(const QString& guid);
    void closeDevice();
    void syncToGamepad();
    GamepadState* targetState();
    int allocateGamepadSlot();
    void releaseGamepadSlot();
    void updateSwitchChannel(int ch, float calibrated);

    SdlInputHandler*    m_Owner = nullptr;
    SDL_Joystick*       m_Joystick = nullptr;
    SDL_JoystickID      m_InstanceId = -1;
    RcDeviceConfig*     m_ActiveConfig = nullptr;
    RcConfigManager*    m_ConfigManager = nullptr;

    float               m_RawValues[8];
    float               m_MappedValues[8];
    bool                m_ButtonStates[32];
    int                 m_GamepadSlot = -1;
    bool                m_MonitorMode = false;
    bool                m_DeviceOpen = false;
    int                 m_AxisEventCount = 0;
};
