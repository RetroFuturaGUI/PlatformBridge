/* The four controller ports, through libogc's PAD functions. Each controller also fills the values every pad has
 (GetButtonState, GetAxis), its buttons named by where they sit: A South, X East, B West, Y North, Z the right shoulder
*/
#include "Controllers.hpp"
#include <ogc/pad.h>

namespace
{
    constexpr float
        stickRange { 100.0f }, //what a stick pushed all the way reports about
        triggerRange { 200.0f }; //what a trigger pulled down to its click reports about

    std::array<uint32_t, PAD_CHANMAX> portIds {}; //the controller in each port (0 if empty)
    bool isInitialized { false };

    float stickValue(const s8 value)
    {
        return std::clamp(static_cast<float>(value) / stickRange, -1.0f, 1.0f);
    }

    float triggerValue(const u8 value)
    {
        return std::clamp(static_cast<float>(value) / triggerRange, 0.0f, 1.0f);
    }

    uint32_t bitIf(const u16 held, const u16 pad, const PlatformBridge::GameCubeButton button)
    {
        return 0 != (held & pad) ? 1u << static_cast<uint32_t>(button) : 0u;
    }

    uint32_t bitIf(const u16 held, const u16 pad, const PlatformBridge::ControllerButton button)
    {
        return 0 != (held & pad) ? 1u << static_cast<uint32_t>(button) : 0u;
    }

    uint32_t gameCubeButtons(const u16 held)
    {
        using enum PlatformBridge::GameCubeButton;
        return bitIf(held, PAD_BUTTON_A, A)
            | bitIf(held, PAD_BUTTON_B, B)
            | bitIf(held, PAD_BUTTON_X, X)
            | bitIf(held, PAD_BUTTON_Y, Y)
            | bitIf(held, PAD_TRIGGER_Z, Z)
            | bitIf(held, PAD_BUTTON_START, Start)
            | bitIf(held, PAD_TRIGGER_L, L)
            | bitIf(held, PAD_TRIGGER_R, R)
            | bitIf(held, PAD_BUTTON_UP, DirectionalPadUp)
            | bitIf(held, PAD_BUTTON_DOWN, DirectionalPadDown)
            | bitIf(held, PAD_BUTTON_LEFT, DirectionalPadLeft)
            | bitIf(held, PAD_BUTTON_RIGHT, DirectionalPadRight);
    }

    uint32_t controllerButtons(const u16 held)
    {
        using enum PlatformBridge::ControllerButton;
        return bitIf(held, PAD_BUTTON_A, South)
            | bitIf(held, PAD_BUTTON_X, East)
            | bitIf(held, PAD_BUTTON_B, West)
            | bitIf(held, PAD_BUTTON_Y, North)
            | bitIf(held, PAD_TRIGGER_Z, RightShoulder)
            | bitIf(held, PAD_BUTTON_START, Start)
            | bitIf(held, PAD_BUTTON_UP, DirectionalPadUp)
            | bitIf(held, PAD_BUTTON_DOWN, DirectionalPadDown)
            | bitIf(held, PAD_BUTTON_LEFT, DirectionalPadLeft)
            | bitIf(held, PAD_BUTTON_RIGHT, DirectionalPadRight);
    }
}

void PlatformBridge::Controllers::NewFrame()
{
    if(!isInitialized)
    {
        PAD_Init();
        isInitialized = true;
    }

    const u32 connectedPorts { PAD_ScanPads() };

    for(int port { 0 }; PAD_CHANMAX > port; ++port)
    {
        uint32_t& id { portIds[static_cast<std::size_t>(port)] };

        if(0 == (connectedPorts & (1u << port)))
        {
            if(0 != id)
                removeController(id);

            id = 0;
            continue;
        }

        if(0 == id)
        {
            Controller connected {};
            connected._PlayerNumber = static_cast<uint32_t>(port) + 1;
            connected._Name = "GameCube Controller";
            connected._Features = ControllerFeatures::Rumble;
            connected._Battery = ControllerBattery::Wired;
            id = addGameCubeController(std::move(connected))._Id;
        }

        Controller* controller { findController(id) };
        GameCubeController* gameCubeController { findGameCubeController(id) };

        if(!controller || !gameCubeController)
            continue;

        const u16 held { PAD_ButtonsHeld(port) };
        gameCubeController->_PreviousButtons = std::exchange(gameCubeController->_Buttons, gameCubeButtons(held));
        gameCubeController->_Axes[static_cast<std::size_t>(GameCubeAxis::StickX)] = stickValue(PAD_StickX(port));
        gameCubeController->_Axes[static_cast<std::size_t>(GameCubeAxis::StickY)] = stickValue(PAD_StickY(port));
        gameCubeController->_Axes[static_cast<std::size_t>(GameCubeAxis::CStickX)] = stickValue(PAD_SubStickX(port));
        gameCubeController->_Axes[static_cast<std::size_t>(GameCubeAxis::CStickY)] = stickValue(PAD_SubStickY(port));
        gameCubeController->_Axes[static_cast<std::size_t>(GameCubeAxis::L)] = triggerValue(PAD_TriggerL(port));
        gameCubeController->_Axes[static_cast<std::size_t>(GameCubeAxis::R)] = triggerValue(PAD_TriggerR(port));

        controller->_PreviousButtons = std::exchange(controller->_Buttons, controllerButtons(held));
        controller->_Axes[static_cast<std::size_t>(ControllerAxis::LeftStickX)] = gameCubeController->_Axes[static_cast<std::size_t>(GameCubeAxis::StickX)];
        controller->_Axes[static_cast<std::size_t>(ControllerAxis::LeftStickY)] = gameCubeController->_Axes[static_cast<std::size_t>(GameCubeAxis::StickY)];
        controller->_Axes[static_cast<std::size_t>(ControllerAxis::RightStickX)] = gameCubeController->_Axes[static_cast<std::size_t>(GameCubeAxis::CStickX)];
        controller->_Axes[static_cast<std::size_t>(ControllerAxis::RightStickY)] = gameCubeController->_Axes[static_cast<std::size_t>(GameCubeAxis::CStickY)];
        controller->_Axes[static_cast<std::size_t>(ControllerAxis::LeftTrigger)] = gameCubeController->_Axes[static_cast<std::size_t>(GameCubeAxis::L)];
        controller->_Axes[static_cast<std::size_t>(ControllerAxis::RightTrigger)] = gameCubeController->_Axes[static_cast<std::size_t>(GameCubeAxis::R)];
    }
}

void PlatformBridge::Controllers::Stop()
{
    for(int port { 0 }; PAD_CHANMAX > port; ++port)
    {
        uint32_t& id { portIds[static_cast<std::size_t>(port)] };

        if(0 == id)
            continue;

        PAD_ControlMotor(port, PAD_MOTOR_STOP);
        removeController(id);
        id = 0;
    }
}

bool PlatformBridge::Controllers::SetRumble(const uint32_t id, const ControllerRumble& rumble)
{
    Controller* controller { findController(id) };

    if(!controller)
        return false;

    const auto port { std::ranges::find(portIds, id) };

    if(portIds.end() == port)
        return false;

    //One motor, which only turns or stands still.
    const bool isTurning { 0.0f < rumble._LowFrequency || 0.0f < rumble._HighFrequency };
    PAD_ControlMotor(static_cast<s32>(port - portIds.begin()), isTurning ? PAD_MOTOR_RUMBLE : PAD_MOTOR_STOP);
    controller->_Rumble = rumble;
    return true;
}