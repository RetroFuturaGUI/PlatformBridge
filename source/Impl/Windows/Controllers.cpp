#include "Controllers.hpp"
#include <Windows.h>
#include <Xinput.h>
#include <chrono>
#include <cmath>
#include <format>
#include <string_view>

namespace
{
    //XInput is loaded at run time. XInputGetStateEx, which also reports the Guide button, and XInputGetCapabilitiesEx, which
    //tells the USB ids, are only exported by ordinal
    using GetStateFunction = DWORD (WINAPI*)(DWORD, XINPUT_STATE*);
    using SetStateFunction = DWORD (WINAPI*)(DWORD, XINPUT_VIBRATION*);
    using GetCapabilitiesFunction = DWORD (WINAPI*)(DWORD, DWORD, XINPUT_CAPABILITIES*);
    using GetBatteryInformationFunction = DWORD (WINAPI*)(DWORD, BYTE, XINPUT_BATTERY_INFORMATION*);

    /// @brief What XInputGetCapabilitiesEx fills: The documented capabilities, then the USB ids
    struct CapabilitiesEx
    {
        XINPUT_CAPABILITIES _Capabilities { };
        WORD
            _VendorId { 0 },
            _ProductId { 0 },
            _ProductVersion { 0 },
            _Unknown1 { 0 };
        DWORD _Unknown2 { 0 };
    };

    using GetCapabilitiesExFunction = DWORD (WINAPI*)(DWORD, DWORD, DWORD, CapabilitiesEx*);

    struct XInputLibrary
    {
        HMODULE _Module { nullptr };
        GetStateFunction _GetState { nullptr };
        SetStateFunction _SetState { nullptr };
        GetCapabilitiesFunction _GetCapabilities { nullptr };
        GetCapabilitiesExFunction _GetCapabilitiesEx { nullptr };
        GetBatteryInformationFunction _GetBatteryInformation { nullptr };
        bool
            _HasTriedLoading { false },
            _ReportsGuide { false };
    };

    constexpr WORD GuideButtonMask { 0x0400 };
    constexpr std::chrono::seconds SlotCheckInterval { 1 };

    XInputLibrary xinput {};
    std::array<uint32_t, XUSER_MAX_COUNT> slotIds {};
    std::chrono::steady_clock::time_point lastSlotCheck {};

    template<typename Function> Function exported(HMODULE module, LPCSTR name)
    {
        return reinterpret_cast<Function>(reinterpret_cast<void*>(GetProcAddress(module, name)));
    }

    void loadXInput()
    {
        if(xinput._HasTriedLoading)
            return;

        xinput._HasTriedLoading = true;

        for(const wchar_t* name : { L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll" })
        {
            xinput._Module = LoadLibraryW(name);

            if(xinput._Module)
                break;
        }

        if(!xinput._Module)
            return;

        xinput._GetState = exported<GetStateFunction>(xinput._Module, MAKEINTRESOURCEA(100));
        xinput._ReportsGuide = nullptr != xinput._GetState;

        if(!xinput._GetState)
            xinput._GetState = exported<GetStateFunction>(xinput._Module, "XInputGetState");

        xinput._SetState = exported<SetStateFunction>(xinput._Module, "XInputSetState");
        xinput._GetCapabilities = exported<GetCapabilitiesFunction>(xinput._Module, "XInputGetCapabilities");
        xinput._GetCapabilitiesEx = exported<GetCapabilitiesExFunction>(xinput._Module, MAKEINTRESOURCEA(108));
        xinput._GetBatteryInformation = exported<GetBatteryInformationFunction>(xinput._Module, "XInputGetBatteryInformation"); //not in xinput9_1_0.
    }

    float stickValue(const SHORT value)
    {
        return 0 > value ? static_cast<float>(value) / 32768.0f : static_cast<float>(value) / 32767.0f;
    }

    PlatformBridge::ControllerBattery readBattery(const DWORD slot)
    {
        if(!xinput._GetBatteryInformation)
            return PlatformBridge::ControllerBattery::Unknown;

        XINPUT_BATTERY_INFORMATION battery {};

        if(ERROR_SUCCESS != xinput._GetBatteryInformation(slot, BATTERY_DEVTYPE_GAMEPAD, &battery))
            return PlatformBridge::ControllerBattery::Unknown;

        if(BATTERY_TYPE_WIRED == battery.BatteryType)
            return PlatformBridge::ControllerBattery::Wired;

        if(BATTERY_TYPE_UNKNOWN == battery.BatteryType || BATTERY_TYPE_DISCONNECTED == battery.BatteryType)
            return PlatformBridge::ControllerBattery::Unknown;

        switch(battery.BatteryLevel)
        {
            case BATTERY_LEVEL_EMPTY:
                return PlatformBridge::ControllerBattery::Empty;
            case BATTERY_LEVEL_LOW:
                return PlatformBridge::ControllerBattery::Low;
            case BATTERY_LEVEL_MEDIUM:
                return PlatformBridge::ControllerBattery::Medium;
            default:
                return PlatformBridge::ControllerBattery::Full;
        }
    }

    /// @brief A controller just found in the slot
    PlatformBridge::Controller describeSlot(const DWORD slot)
    {
        PlatformBridge::Controller controller {};
        controller._PlayerNumber = static_cast<uint32_t>(slot) + 1;
        controller._Kind = PlatformBridge::ControllerKind::Xbox; //XInput only knows XBox Controller layout
        controller._Features = PlatformBridge::ControllerFeatures::Rumble;

        BYTE subType { XINPUT_DEVSUBTYPE_GAMEPAD };
        CapabilitiesEx capabilitiesEx {};

        if(xinput._GetCapabilitiesEx && ERROR_SUCCESS == xinput._GetCapabilitiesEx(1, slot, 0, &capabilitiesEx))
        {
            controller._VendorId = capabilitiesEx._VendorId;
            controller._ProductId = capabilitiesEx._ProductId;
            subType = capabilitiesEx._Capabilities.SubType;
        }
        else if(XINPUT_CAPABILITIES capabilities {}; xinput._GetCapabilities && ERROR_SUCCESS == xinput._GetCapabilities(slot, 0, &capabilities))
            subType = capabilities.SubType;

        std::string_view kindName { "Controller" };

        switch(subType)
        {
            case XINPUT_DEVSUBTYPE_WHEEL:
                kindName = "Wheel";
            break;
            case XINPUT_DEVSUBTYPE_ARCADE_STICK:
                kindName = "Arcade stick";
            break;
            case XINPUT_DEVSUBTYPE_FLIGHT_STICK:
                kindName = "Flight stick";
            break;
            case XINPUT_DEVSUBTYPE_DANCE_PAD:
                kindName = "Dance pad";
            break;
            case XINPUT_DEVSUBTYPE_GUITAR:
            case XINPUT_DEVSUBTYPE_GUITAR_ALTERNATE:
            case XINPUT_DEVSUBTYPE_GUITAR_BASS:
                kindName = "Guitar";
            break;
            case XINPUT_DEVSUBTYPE_DRUM_KIT:
                kindName = "Drum kit";
            break;
            case XINPUT_DEVSUBTYPE_ARCADE_PAD:
                kindName = "Arcade pad";
            break;
            default:
            break;
        }

        controller._Name = std::format("XInput {} {}", kindName, slot + 1);
        controller._Battery = readBattery(slot);

        if(PlatformBridge::ControllerBattery::Wired != controller._Battery && PlatformBridge::ControllerBattery::Unknown != controller._Battery)
            controller._Features = controller._Features | PlatformBridge::ControllerFeatures::Battery;

        return controller;
    }

    void readState(PlatformBridge::Controller& controller, const XINPUT_STATE& state)
    {
        using PlatformBridge::ControllerButton;

        constexpr std::array<std::pair<int, ControllerButton>, 14> ButtonMasks
        {{
            { XINPUT_GAMEPAD_A, ControllerButton::South },
            { XINPUT_GAMEPAD_B, ControllerButton::East },
            { XINPUT_GAMEPAD_X, ControllerButton::West },
            { XINPUT_GAMEPAD_Y, ControllerButton::North },
            { XINPUT_GAMEPAD_LEFT_SHOULDER, ControllerButton::LeftShoulder },
            { XINPUT_GAMEPAD_RIGHT_SHOULDER, ControllerButton::RightShoulder },
            { XINPUT_GAMEPAD_LEFT_THUMB, ControllerButton::LeftStick },
            { XINPUT_GAMEPAD_RIGHT_THUMB, ControllerButton::RightStick },
            { XINPUT_GAMEPAD_BACK, ControllerButton::Back },
            { XINPUT_GAMEPAD_START, ControllerButton::Start },
            { XINPUT_GAMEPAD_DPAD_UP, ControllerButton::DirectionalPadUp },
            { XINPUT_GAMEPAD_DPAD_DOWN, ControllerButton::DirectionalPadDown },
            { XINPUT_GAMEPAD_DPAD_LEFT, ControllerButton::DirectionalPadLeft },
            { XINPUT_GAMEPAD_DPAD_RIGHT, ControllerButton::DirectionalPadRight }
        }};

        const XINPUT_GAMEPAD& gamepad { state.Gamepad };
        uint32_t buttons { 0 };

        for(const auto& [mask, button] : ButtonMasks)
        {
            if(0 != (gamepad.wButtons & mask))
                buttons |= 1u << static_cast<uint32_t>(button);
        }

        if(xinput._ReportsGuide && 0 != (gamepad.wButtons & GuideButtonMask))
            buttons |= 1u << static_cast<uint32_t>(ControllerButton::Guide);

        controller._Buttons = buttons;
        controller._Axes =
        {
            stickValue(gamepad.sThumbLX),
            stickValue(gamepad.sThumbLY),
            stickValue(gamepad.sThumbRX),
            stickValue(gamepad.sThumbRY),
            static_cast<float>(gamepad.bLeftTrigger) / 255.0f,
            static_cast<float>(gamepad.bRightTrigger) / 255.0f
        };
    }
}

void PlatformBridge::Controllers::NewFrame()
{
    for(Controller& controller : _controllers)
        controller._PreviousButtons = controller._Buttons;

    loadXInput();

    if(!xinput._GetState)
        return;

    const std::chrono::steady_clock::time_point now { std::chrono::steady_clock::now() };
    const bool isSlotCheck { now - lastSlotCheck >= SlotCheckInterval };

    if(isSlotCheck)
        lastSlotCheck = now;

    for(DWORD slot = 0; XUSER_MAX_COUNT > slot; ++slot)
    {
        uint32_t& slotId { slotIds[slot] };

        if(0 == slotId && !isSlotCheck)
            continue;

        XINPUT_STATE state {};

        if(ERROR_SUCCESS != xinput._GetState(slot, &state))
        {
            if(0 != slotId)
                removeController(slotId);

            slotId = 0;
            continue;
        }

        if(0 == slotId)
            slotId = addController(describeSlot(slot))._Id;

        Controller* controller { findController(slotId) };

        if(!controller)
            continue;

        readState(*controller, state);

        //A wireless pad's battery drains slowly, so it's read with the slot check
        if(isSlotCheck && ControllerFeatures::None != (controller->_Features & ControllerFeatures::Battery))
            controller->_Battery = readBattery(slot);
    }
}

void PlatformBridge::Controllers::Stop()
{
    for(const Controller& controller : _controllers)
        SetRumble(controller._Id, {});

    _controllers.clear();
    slotIds = {};
}

bool PlatformBridge::Controllers::SetRumble(const uint32_t id, const ControllerRumble& rumble)
{
    Controller* controller { findController(id) };

    if(!controller)
        return false;

    if(!xinput._SetState)
        return false;

    const auto motorSpeed = [](const float strength)
    {
        return static_cast<WORD>(std::lround(std::clamp(strength, 0.0f, 1.0f) * 65535.0f));
    };

    XINPUT_VIBRATION vibration
    {
        .wLeftMotorSpeed = motorSpeed(rumble._LowFrequency),
        .wRightMotorSpeed = motorSpeed(rumble._HighFrequency)
    };

    if(ERROR_SUCCESS != xinput._SetState(controller->_PlayerNumber - 1, &vibration))
        return false;

    controller->_Rumble = rumble;
    return true;
}