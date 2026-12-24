#pragma once
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#if defined(TARGET_PLATFORM_ANDROID)
struct AInputEvent;
#endif

namespace PlatformBridge
{
    /// @brief A controller's buttons, named by where they sit, so the same name means the same place on every pad. The face
    ///        buttons also go by what Xbox and PlayStation pads print on them. A Nintendo pad prints A on the East button and B
    ///        on the South one, so ask for those by place
    enum class ControllerButton : uint32_t
    {
        South,
        East,
        West,
        North,
        LeftShoulder,
        RightShoulder,
        LeftStick, //the stick pressed in
        RightStick,
        Back,
        Start,
        Guide, //the logo button in the middle
        DirectionalPadUp,
        DirectionalPadDown,
        DirectionalPadLeft,
        DirectionalPadRight,
        Count,

        //Xbox
        A = South,
        B = East,
        X = West,
        Y = North,
        View = Back,
        Menu = Start,

        //PlayStation
        Cross = South,
        Circle = East,
        Square = West,
        Triangle = North,
        L1 = LeftShoulder,
        R1 = RightShoulder,
        Share = Back,
        Options = Start,

        Home = Guide
    };

    /// @brief A controller's analog values. A stick reads from -1 to 1, right and up positive; a trigger from 0, let go, to 1,
    ///        pulled all the way. They are as the controller reports them, with no dead zone taken off
    enum class ControllerAxis : uint32_t
    {
        LeftStickX,
        LeftStickY,
        RightStickX,
        RightStickY,
        LeftTrigger,
        RightTrigger,
        Count
    };

    /// @brief Whose layout a controller follows, from its USB vendor. Unknown when the system doesn't say
    enum class ControllerKind : uint32_t
    {
        Unknown,
        Xbox,
        PlayStation,
        Nintendo,
        WiiRemote, //Controllers::GetWiiRemote
        GameCube //Controllers::GetGameCubeController
    };

    /// @brief What a controller can do besides its buttons and axes. A mask
    enum class ControllerFeatures : uint32_t
    {
        None = 0,
        Rumble = 1,
        Battery = 1 << 1
    };

    constexpr ControllerFeatures operator|(const ControllerFeatures left, const ControllerFeatures right)
    {
        return static_cast<ControllerFeatures>(static_cast<uint32_t>(left) | static_cast<uint32_t>(right));
    }

    constexpr ControllerFeatures operator&(const ControllerFeatures left, const ControllerFeatures right)
    {
        return static_cast<ControllerFeatures>(static_cast<uint32_t>(left) & static_cast<uint32_t>(right));
    }

    /// @brief How full a wireless controller's battery is. Wired when it runs on the cable, Unknown when it can't tell
    enum class ControllerBattery : uint32_t
    {
        Unknown,
        Wired,
        Empty,
        Low,
        Medium,
        Full
    };

    /// @brief Whether a button is up or down, and whether that changed since the frame before
    enum class ControllerButtonState : uint32_t
    {
        Up,
        Pressed, //went down this frame
        Held,
        Released //came up this frame
    };

    /// @brief How strongly a controller's two motors turn, each from 0, still, to 1, full. The low-frequency motor is the heavy
    ///        one in the left grip, the high-frequency motor the light one in the right
    struct ControllerRumble
    {
        float
            _LowFrequency { 0.0f },
            _HighFrequency { 0.0f };
    };

    /// @brief One connected controller, as it was at the start of the frame
    struct Controller
    {
        uint32_t
            _Id { 0 },
            _PlayerNumber { 0 };
        std::string _Name {};
        uint16_t
            _VendorId { 0 }, //USB's, 0 when the system doesn't know or won't tell
            _ProductId { 0 };
        ControllerKind _Kind { ControllerKind::Unknown };
        ControllerFeatures _Features { ControllerFeatures::None };
        ControllerBattery _Battery { ControllerBattery::Unknown };
        uint32_t
            _Buttons { 0 }, //1 << ControllerButton for each button held down
            _PreviousButtons { 0 };
        std::array<float, static_cast<std::size_t>(ControllerAxis::Count)> _Axes {};
        ControllerRumble _Rumble {};
    };

    /// @brief A Wii Remote's buttons, as printed on it
    enum class WiiRemoteButton : uint32_t
    {
        A,
        B,
        One,
        Two,
        Plus,
        Minus,
        Home,
        DirectionalPadUp,
        DirectionalPadDown,
        DirectionalPadLeft,
        DirectionalPadRight,
        Count
    };

    /// @brief A direction or a turn along the Wii Remote's own axes
    struct WiiRemoteVector
    {
        float
            _X { 0.0f },
            _Y { 0.0f },
            _Z { 0.0f };
    };

    /// @brief A bright spot the Wii Remote's camera sees, such as one LED group of a sensor bar
    struct WiiRemoteInfraredDot
    {
        float
            _X { 0.0f }, //0 to 1 (across the view)
            _Y { 0.0f }, //0 to 1 (bottom to top)
            _Size { 0.0f }; //0 to 1. 0 when the report doesn't carry it
        bool _IsSeen { false };
    };

    /// @brief One connected Wii Remote's buttons and sensors, as they were at the start of the frame
    struct WiiRemote
    {
        uint32_t
            _Id { 0 },
            _Buttons { 0 },
            _PreviousButtons { 0 };
        std::array<WiiRemoteInfraredDot, 4> _InfraredDots {};
        WiiRemoteVector
            _Acceleration {}, //g. About 1 along +z lying still face up
            _AngularVelocity {}, //degrees per second around each axis, from the last report. 0 without a MotionPlus!
            _Turned {}; //degrees around each axis since the frame before, from every report in between
        bool _HasMotionPlus { false };
    };

    /// @brief A GameCube controller's buttons, as printed on it
    enum class GameCubeButton : uint32_t
    {
        A,
        B,
        X,
        Y,
        Z,
        Start,
        L,
        R,
        DirectionalPadUp,
        DirectionalPadDown,
        DirectionalPadLeft,
        DirectionalPadRight,
        Count
    };

    /// @brief A GameCube controller's analog values. A stick reads from -1 to 1, right and up positive. A trigger from 0, let go, to 1, pulled down to its click
    enum class GameCubeAxis : uint32_t
    {
        StickX,
        StickY,
        CStickX,
        CStickY,
        L,
        R,
        Count
    };

    /// @brief One connected GameCube controller's buttons and axes, as they were at the start of the frame
    struct GameCubeController
    {
        uint32_t
            _Id { 0 },
            _Buttons { 0 },
            _PreviousButtons { 0 };
        std::array<float, static_cast<std::size_t>(GameCubeAxis::Count)> _Axes {};
    };

    class Controllers
    {
    public:
        /// @brief Reads every controller anew, notices the ones connected or gone, and keeps the frame before's buttons. Input::NewFrame
        ///        calls it, once per frame on the windows' thread, so every read until the next frame returns the same
        static void NewFrame();

        /// @brief Turns every controller's rumble off and lets go of them. Input::Stop calls it as the app ends
        static void Stop();

        /// @brief Returns the connected controllers, in the order they were connected
        static const std::vector<Controller>& GetControllers();

        /// @brief Returns the controller with that id, or nullptr once it is gone
        static const Controller* GetController(const uint32_t id);

        /// @brief Returns whether the button is up or down, and whether it went so this frame. Up for a controller that is gone
        static ControllerButtonState GetButtonState(const uint32_t id, const ControllerButton button);

        static bool IsButtonDown(const uint32_t id, const ControllerButton button);

        /// @brief Returns the axis' value, 0 for a controller that is gone
        static float GetAxis(const uint32_t id, const ControllerAxis axis);

        /// @brief Turns the controller's motors, until it is set again. Returns whether the controller took it
        static bool SetRumble(const uint32_t id, const ControllerRumble& rumble);

        /// @brief Returns the Wii Remote with that id, or nullptr when the controller isn't a Wii Remote or is gone. Read on Windows so far
        static const WiiRemote* GetWiiRemote(const uint32_t id);

        /// @brief Returns whether the Wii Remote's button is up or down, and whether it went so this frame. Up for a controller that isn't a Wii Remote or is gone
        static ControllerButtonState GetWiiRemoteButtonState(const uint32_t id, const WiiRemoteButton button);

        static bool IsWiiRemoteButtonDown(const uint32_t id, const WiiRemoteButton button);

        /// @brief Returns the GameCube controller with that id, or nullptr when the controller isn't one or is gone. Read on the GameCube so far
        static const GameCubeController* GetGameCubeController(const uint32_t id);

        /// @brief Returns whether the GameCube controller's button is up or down, and whether it went so this frame. Up for a
        ///        controller that isn't one or is gone
        static ControllerButtonState GetGameCubeButtonState(const uint32_t id, const GameCubeButton button);

        static bool IsGameCubeButtonDown(const uint32_t id, const GameCubeButton button);

        /// @brief Returns the GameCube controller's axis, 0 for a controller that isn't one or is gone
        static float GetGameCubeAxis(const uint32_t id, const GameCubeAxis axis);

#if defined(TARGET_PLATFORM_ANDROID)
        /// @brief Takes a key or motion event if a controller sent it, and returns whether it did. The system's input arrives at
        ///        the app's thread (the Surface reads it), which calls this before it treats the event as a touch or a key
        static bool PushEvent(const AInputEvent* event);
#endif

    private:
        Controllers() = default;
        ~Controllers() = default;
        Controllers(const Controllers&) = delete;
        Controllers(Controllers&&) = delete;
        void operator=(const Controllers&) = delete;
        void operator=(Controllers&&) = delete;

        /// @brief Adds a controller just connected, giving it its id, and returns it
        static Controller& addController(Controller controller);

        static void removeController(const uint32_t id);

        static Controller* findController(const uint32_t id);

        /// @brief Adds a Wii Remote just connected, as a controller and with its sensors, and returns its sensors
        static WiiRemote& addWiiRemote(Controller controller);

        static WiiRemote* findWiiRemote(const uint32_t id);

        /// @brief Adds a GameCube controller just connected as a controller and with its own buttons and returns the latter
        static GameCubeController& addGameCubeController(Controller controller);

        static GameCubeController* findGameCubeController(const uint32_t id);

        /// @brief Whether the button is up or down, from the masks of the buttons held this frame and the frame before
        static ControllerButtonState buttonState(const uint32_t buttons, const uint32_t previousButtons, const uint32_t button);

        /// @brief The layout a USB vendor's controllers follow
        static ControllerKind kindOfVendor(const uint16_t vendorId);

        static inline std::vector<Controller> _controllers {};
        static inline std::vector<WiiRemote> _wiiRemotes {};
        static inline std::vector<GameCubeController> _gameCubeControllers {};
        static inline uint32_t _nextId { 1 };
    };

    inline const std::vector<Controller>& Controllers::GetControllers()
    {
        return _controllers;
    }

    inline const Controller* Controllers::GetController(const uint32_t id)
    {
        return findController(id);
    }

    inline ControllerButtonState Controllers::GetButtonState(const uint32_t id, const ControllerButton button)
    {
        const Controller* controller { findController(id) };

        if(!controller)
            return ControllerButtonState::Up;

        return buttonState(controller->_Buttons, controller->_PreviousButtons, static_cast<uint32_t>(button));
    }

    inline bool Controllers::IsButtonDown(const uint32_t id, const ControllerButton button)
    {
        const Controller* controller { findController(id) };

        if(!controller)
            return false;

        return 0 != (controller->_Buttons & (1u << static_cast<uint32_t>(button)));
    }

    inline float Controllers::GetAxis(const uint32_t id, const ControllerAxis axis)
    {
        const Controller* controller { findController(id) };

        if(!controller)
            return 0.0f;

        return controller->_Axes[static_cast<std::size_t>(axis)];
    }

    inline const WiiRemote* Controllers::GetWiiRemote(const uint32_t id)
    {
        return findWiiRemote(id);
    }

    inline ControllerButtonState Controllers::GetWiiRemoteButtonState(const uint32_t id, const WiiRemoteButton button)
    {
        const WiiRemote* wiiRemote { findWiiRemote(id) };

        if(!wiiRemote)
            return ControllerButtonState::Up;

        return buttonState(wiiRemote->_Buttons, wiiRemote->_PreviousButtons, static_cast<uint32_t>(button));
    }

    inline bool Controllers::IsWiiRemoteButtonDown(const uint32_t id, const WiiRemoteButton button)
    {
        const WiiRemote* wiiRemote { findWiiRemote(id) };

        if(!wiiRemote)
            return false;

        return 0 != (wiiRemote->_Buttons & (1u << static_cast<uint32_t>(button)));
    }

    inline const GameCubeController* Controllers::GetGameCubeController(const uint32_t id)
    {
        return findGameCubeController(id);
    }

    inline ControllerButtonState Controllers::GetGameCubeButtonState(const uint32_t id, const GameCubeButton button)
    {
        const GameCubeController* gameCubeController { findGameCubeController(id) };

        if(!gameCubeController)
            return ControllerButtonState::Up;

        return buttonState(gameCubeController->_Buttons, gameCubeController->_PreviousButtons, static_cast<uint32_t>(button));
    }

    inline bool Controllers::IsGameCubeButtonDown(const uint32_t id, const GameCubeButton button)
    {
        const GameCubeController* gameCubeController { findGameCubeController(id) };

        if(!gameCubeController)
            return false;

        return 0 != (gameCubeController->_Buttons & (1u << static_cast<uint32_t>(button)));
    }

    inline float Controllers::GetGameCubeAxis(const uint32_t id, const GameCubeAxis axis)
    {
        const GameCubeController* gameCubeController { findGameCubeController(id) };

        if(!gameCubeController)
            return 0.0f;

        return gameCubeController->_Axes[static_cast<std::size_t>(axis)];
    }

    inline Controller& Controllers::addController(Controller controller)
    {
        controller._Id = _nextId++;

        if(ControllerKind::Unknown == controller._Kind)
            controller._Kind = kindOfVendor(controller._VendorId);

        return _controllers.emplace_back(std::move(controller));
    }

    inline void Controllers::removeController(const uint32_t id)
    {
        std::erase_if(_controllers, [id](const Controller& controller) { return id == controller._Id; });
        std::erase_if(_wiiRemotes, [id](const WiiRemote& wiiRemote) { return id == wiiRemote._Id; });
        std::erase_if(_gameCubeControllers, [id](const GameCubeController& gameCubeController) { return id == gameCubeController._Id; });
    }

    inline Controller* Controllers::findController(const uint32_t id)
    {
        const auto found { std::ranges::find(_controllers, id, &Controller::_Id) };
        return _controllers.end() == found ? nullptr : &*found;
    }

    inline WiiRemote& Controllers::addWiiRemote(Controller controller)
    {
        controller._Kind = ControllerKind::WiiRemote;
        return _wiiRemotes.emplace_back(WiiRemote
        {
            ._Id = addController(std::move(controller))._Id,
            ._Buttons = 0,
            ._PreviousButtons = 0,
            ._InfraredDots = {},
            ._Acceleration = {},
            ._AngularVelocity = {},
            ._Turned = {},
            ._HasMotionPlus = false
        });
    }

    inline WiiRemote* Controllers::findWiiRemote(const uint32_t id)
    {
        const auto found { std::ranges::find(_wiiRemotes, id, &WiiRemote::_Id) };
        return _wiiRemotes.end() == found ? nullptr : &*found;
    }

    inline GameCubeController& Controllers::addGameCubeController(Controller controller)
    {
        controller._Kind = ControllerKind::GameCube;
        return _gameCubeControllers.emplace_back(GameCubeController
        {
            ._Id = addController(std::move(controller))._Id,
            ._Buttons = 0,
            ._PreviousButtons = 0,
            ._Axes = {}
        });
    }

    inline GameCubeController* Controllers::findGameCubeController(const uint32_t id)
    {
        const auto found { std::ranges::find(_gameCubeControllers, id, &GameCubeController::_Id) };
        return _gameCubeControllers.end() == found ? nullptr : &*found;
    }

    inline ControllerButtonState Controllers::buttonState(const uint32_t buttons, const uint32_t previousButtons, const uint32_t button)
    {
        const uint32_t bit { 1u << button };
        const bool
            isDown { 0 != (buttons & bit) },
            wasDown { 0 != (previousButtons & bit) };

        if(isDown)
            return wasDown ? ControllerButtonState::Held : ControllerButtonState::Pressed;

        return wasDown ? ControllerButtonState::Released : ControllerButtonState::Up;
    }

    inline ControllerKind Controllers::kindOfVendor(const uint16_t vendorId)
    {
        switch(vendorId)
        {
            case 0x045E:
                return ControllerKind::Xbox; //Microsoft.
            case 0x054C:
                return ControllerKind::PlayStation; //Sony.
            case 0x057E:
                return ControllerKind::Nintendo;
            default:
                return ControllerKind::Unknown;
        }
    }
}