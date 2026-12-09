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
        Nintendo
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

        /// @brief The layout a USB vendor's controllers follow
        static ControllerKind kindOfVendor(const uint16_t vendorId);

        static inline std::vector<Controller> _controllers {};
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

        const uint32_t bit { 1u << static_cast<uint32_t>(button) };
        const bool
            isDown { 0 != (controller->_Buttons & bit) },
            wasDown { 0 != (controller->_PreviousButtons & bit) };

        if(isDown)
            return wasDown ? ControllerButtonState::Held : ControllerButtonState::Pressed;

        return wasDown ? ControllerButtonState::Released : ControllerButtonState::Up;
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
    }

    inline Controller* Controllers::findController(const uint32_t id)
    {
        const auto found { std::ranges::find(_controllers, id, &Controller::_Id) };
        return _controllers.end() == found ? nullptr : &*found;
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