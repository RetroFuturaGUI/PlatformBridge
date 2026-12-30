#include "Controllers.hpp"
#include <linux/input.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <optional>
#include <system_error>

//Controllers are read through evdev: each one is a /dev/input/event* file, which the system lets the seated user open
namespace
{
    constexpr std::chrono::seconds ScanInterval { 1 }; //how often /dev/input is looked through for controllers connected since
    constexpr std::size_t BitsPerLong { sizeof(unsigned long) * 8 };
    template<std::size_t BitCount> using BitArray = std::array<unsigned long, (BitCount + BitsPerLong - 1) / BitsPerLong>;

    template<std::size_t LongCount> bool hasBit(const std::array<unsigned long, LongCount>& bits, const uint32_t bit)
    {
        return 0 != (bits[bit / BitsPerLong] & (1ul << (bit % BitsPerLong)));
    }

    struct AxisRange
    {
        int32_t
            _Minimum { 0 },
            _Maximum { 0 };
        bool _IsPresent { false };
    };

    struct EventDevice
    {
        uint32_t _Id { 0 };
        int _FileDescriptor { -1 };
        std::string _Path {};
        std::array<AxisRange, ABS_CNT> _Ranges {};
        int16_t _EffectId { -1 }; //the rumble effect uploaded to it, -1 before the first
        bool _HasAnalogTriggers { false };
    };

    std::vector<EventDevice> devices {};
    std::vector<std::string> otherPaths {};
    std::chrono::steady_clock::time_point lastScan {};

    EventDevice* findDevice(const uint32_t id)
    {
        const auto found { std::ranges::find(devices, id, &EventDevice::_Id) };
        return devices.end() == found ? nullptr : &*found;
    }

    /// @brief value from the axis' range to -1..1, or to 0..1 for a trigger
    float normalized(const AxisRange& range, const int32_t value, const bool isTrigger)
    {
        if(range._Maximum <= range._Minimum)
            return 0.0f;

        const float share { static_cast<float>(value - range._Minimum) / static_cast<float>(range._Maximum - range._Minimum) };
        return isTrigger ? std::clamp(share, 0.0f, 1.0f) : std::clamp(share * 2.0f - 1.0f, -1.0f, 1.0f);
    }

    void setButton(PlatformBridge::Controller& controller, const PlatformBridge::ControllerButton button, const bool isDown)
    {
        const uint32_t bit { 1u << static_cast<uint32_t>(button) };
        controller._Buttons = isDown ? controller._Buttons | bit : controller._Buttons & ~bit;
    }

    void setAxis(PlatformBridge::Controller& controller, const PlatformBridge::ControllerAxis axis, const float value)
    {
        controller._Axes[static_cast<std::size_t>(axis)] = value;
    }

    void readKey(PlatformBridge::Controller& controller, const EventDevice& device, const uint16_t code, const bool isDown)
    {
        using PlatformBridge::ControllerAxis;
        using PlatformBridge::ControllerButton;

        switch(code)
        {
            case BTN_SOUTH: setButton(controller, ControllerButton::South, isDown); break;
            case BTN_EAST: setButton(controller, ControllerButton::East, isDown); break;
            case BTN_WEST: setButton(controller, ControllerButton::West, isDown); break;
            case BTN_NORTH: setButton(controller, ControllerButton::North, isDown); break;
            case BTN_TL: setButton(controller, ControllerButton::LeftShoulder, isDown); break;
            case BTN_TR: setButton(controller, ControllerButton::RightShoulder, isDown); break;
            case BTN_THUMBL: setButton(controller, ControllerButton::LeftStick, isDown); break;
            case BTN_THUMBR: setButton(controller, ControllerButton::RightStick, isDown); break;
            case BTN_SELECT: setButton(controller, ControllerButton::Back, isDown); break;
            case BTN_START: setButton(controller, ControllerButton::Start, isDown); break;
            case BTN_MODE: setButton(controller, ControllerButton::Guide, isDown); break;
            case BTN_DPAD_UP: setButton(controller, ControllerButton::DirectionalPadUp, isDown); break;
            case BTN_DPAD_DOWN: setButton(controller, ControllerButton::DirectionalPadDown, isDown); break;
            case BTN_DPAD_LEFT: setButton(controller, ControllerButton::DirectionalPadLeft, isDown); break;
            case BTN_DPAD_RIGHT: setButton(controller, ControllerButton::DirectionalPadRight, isDown); break;
            //Pads without analog triggers press them as buttons.
            case BTN_TL2:
                if(!device._HasAnalogTriggers)
                    setAxis(controller, ControllerAxis::LeftTrigger, isDown ? 1.0f : 0.0f);
            break;
            case BTN_TR2:
                if(!device._HasAnalogTriggers)
                    setAxis(controller, ControllerAxis::RightTrigger, isDown ? 1.0f : 0.0f);
            break;
            default:
            break;
        }
    }

    void readAxis(PlatformBridge::Controller& controller, const EventDevice& device, const uint16_t code, const int32_t value)
    {
        using PlatformBridge::ControllerAxis;
        using PlatformBridge::ControllerButton;

        if(ABS_CNT <= code)
            return;

        const AxisRange& range { device._Ranges[code] };

        switch(code)
        {
            case ABS_X: setAxis(controller, ControllerAxis::LeftStickX, normalized(range, value, false)); break;
            case ABS_Y: setAxis(controller, ControllerAxis::LeftStickY, -normalized(range, value, false)); break; //evdev counts down.
            case ABS_RX: setAxis(controller, ControllerAxis::RightStickX, normalized(range, value, false)); break;
            case ABS_RY: setAxis(controller, ControllerAxis::RightStickY, -normalized(range, value, false)); break;
            case ABS_Z:
            case ABS_BRAKE:
                setAxis(controller, ControllerAxis::LeftTrigger, normalized(range, value, true));
            break;
            case ABS_RZ:
            case ABS_GAS:
                setAxis(controller, ControllerAxis::RightTrigger, normalized(range, value, true));
            break;
            case ABS_HAT0X:
                setButton(controller, ControllerButton::DirectionalPadLeft, 0 > value);
                setButton(controller, ControllerButton::DirectionalPadRight, 0 < value);
            break;
            case ABS_HAT0Y:
                setButton(controller, ControllerButton::DirectionalPadUp, 0 > value);
                setButton(controller, ControllerButton::DirectionalPadDown, 0 < value);
            break;
            default:
            break;
        }
    }

    /// @brief Reads every key and axis as they are now. When the controller is opened, and after the system dropped events
    void readWhole(PlatformBridge::Controller& controller, EventDevice& device)
    {
        BitArray<KEY_CNT> keys {};

        if(0 <= ioctl(device._FileDescriptor, EVIOCGKEY(sizeof(keys)), keys.data()))
        {
            controller._Buttons = 0;

            for(uint32_t code { BTN_MISC }; BTN_TRIGGER_HAPPY > code; ++code)
                readKey(controller, device, static_cast<uint16_t>(code), hasBit(keys, code));
        }

        for(uint16_t code { 0 }; ABS_CNT > code; ++code)
        {
            if(!device._Ranges[code]._IsPresent)
                continue;

            input_absinfo info {};

            if(0 <= ioctl(device._FileDescriptor, EVIOCGABS(code), &info))
                readAxis(controller, device, code, info.value);
        }
    }

    /// @brief Opens the event file and returns the controller in it, or nothing when it is none
    std::optional<PlatformBridge::Controller> openDevice(const std::string& path, EventDevice& device)
    {
        //Writable to rumble. Read-only still reads it
        device._FileDescriptor = open(path.c_str(), O_RDWR | O_NONBLOCK | O_CLOEXEC);

        if(0 > device._FileDescriptor)
            device._FileDescriptor = open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);

        if(0 > device._FileDescriptor)
            return std::nullopt;

        BitArray<KEY_CNT> keyBits {};
        BitArray<ABS_CNT> axisBits {};
        BitArray<FF_CNT> effectBits {};
        ioctl(device._FileDescriptor, EVIOCGBIT(EV_KEY, sizeof(keyBits)), keyBits.data());
        ioctl(device._FileDescriptor, EVIOCGBIT(EV_ABS, sizeof(axisBits)), axisBits.data());

        //A gamepad has the South button. A touchpad or the motion sensors of the same pad are files of their own without it
        if(!hasBit(keyBits, BTN_GAMEPAD))
        {
            close(device._FileDescriptor);
            device._FileDescriptor = -1;
            return std::nullopt;
        }

        device._Path = path;

        for(uint16_t code { 0 }; ABS_CNT > code; ++code)
        {
            input_absinfo info {};

            if(!hasBit(axisBits, code) || 0 > ioctl(device._FileDescriptor, EVIOCGABS(code), &info))
                continue;

            device._Ranges[code] = AxisRange { ._Minimum = info.minimum, ._Maximum = info.maximum, ._IsPresent = true };
        }

        device._HasAnalogTriggers = device._Ranges[ABS_Z]._IsPresent || device._Ranges[ABS_BRAKE]._IsPresent;

        PlatformBridge::Controller controller {};
        std::array<char, 256> name {};

        if(0 <= ioctl(device._FileDescriptor, EVIOCGNAME(name.size() - 1), name.data()))
            controller._Name = name.data();

        input_id ids {};

        if(0 <= ioctl(device._FileDescriptor, EVIOCGID, &ids))
        {
            controller._VendorId = ids.vendor;
            controller._ProductId = ids.product;
        }

        const bool isWritable { 0 != (O_RDWR & fcntl(device._FileDescriptor, F_GETFL)) };

        if(isWritable && 0 <= ioctl(device._FileDescriptor, EVIOCGBIT(EV_FF, sizeof(effectBits)), effectBits.data()) && hasBit(effectBits, FF_RUMBLE))
            controller._Features = PlatformBridge::ControllerFeatures::Rumble;

        return controller;
    }
}

void PlatformBridge::Controllers::NewFrame()
{
    for(Controller& controller : _controllers)
        controller._PreviousButtons = controller._Buttons;

    const std::chrono::steady_clock::time_point now { std::chrono::steady_clock::now() };

    if(now - lastScan >= ScanInterval)
    {
        lastScan = now;
        std::error_code error {};
        std::vector<std::string> presentPaths {};

        for(const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator("/dev/input", error))
        {
            std::string path { entry.path().string() };

            if(!entry.path().filename().string().starts_with("event"))
                continue;

            presentPaths.push_back(path);

            if(std::ranges::contains(otherPaths, path) || std::ranges::contains(devices, path, &EventDevice::_Path))
                continue;

            EventDevice device {};
            std::optional<Controller> controller { openDevice(path, device) };

            if(!controller)
            {
                otherPaths.push_back(std::move(path));
                continue;
            }

            Controller& added { addController(std::move(*controller)) };
            device._Id = added._Id;
            readWhole(added, device);
            devices.push_back(std::move(device));
        }

        //A file gone may come back as another device under the same name
        std::erase_if(otherPaths, [&presentPaths](const std::string& path) { return !std::ranges::contains(presentPaths, path); });
    }

    std::vector<uint32_t> goneIds {};

    for(EventDevice& device : devices)
    {
        Controller* controller { findController(device._Id) };

        if(!controller)
            continue;

        std::array<input_event, 64> events {};

        while(true)
        {
            const ssize_t readSize { read(device._FileDescriptor, events.data(), sizeof(events)) };

            if(0 > readSize)
            {
                if(EAGAIN != errno && EWOULDBLOCK != errno)
                    goneIds.push_back(device._Id); //unplugged is ENODEV

                break;
            }

            const std::size_t eventCount { static_cast<std::size_t>(readSize) / sizeof(input_event) };

            for(size_t index { 0 }; eventCount > index; ++index)
            {
                const input_event& event { events[index] };

                if(EV_KEY == event.type)
                    readKey(*controller, device, event.code, 0 != event.value);
                else if(EV_ABS == event.type)
                    readAxis(*controller, device, event.code, event.value);
                else if(EV_SYN == event.type && SYN_DROPPED == event.code)
                    readWhole(*controller, device);
            }

            if(events.size() > eventCount)
                break;
        }
    }

    for(const uint32_t id : goneIds)
    {
        std::erase_if(devices, [id](EventDevice& device)
        {
            if(id != device._Id)
                return false;

            close(device._FileDescriptor);
            return true;
        });

        removeController(id);
    }
}

void PlatformBridge::Controllers::Stop()
{
    for(const Controller& controller : _controllers)
        SetRumble(controller._Id, {});

    for(const EventDevice& device : devices)
        close(device._FileDescriptor);

    devices.clear();
    otherPaths.clear();
    _controllers.clear();
}

bool PlatformBridge::Controllers::SetRumble(const uint32_t id, const ControllerRumble& rumble)
{
    Controller* controller { findController(id) };

    if(!controller)
        return false;

    EventDevice* device { findDevice(id) };

    if(!device)
        return false;

    if(ControllerFeatures::None == (controller->_Features & ControllerFeatures::Rumble))
        return false;

    const auto magnitude = [](const float strength)
    {
        return static_cast<uint16_t>(std::lround(std::clamp(strength, 0.0f, 1.0f) * 65535.0f));
    };

    //The effect is uploaded again with the new strengths under the same id, and plays until it is stopped
    ff_effect effect {};
    effect.type = FF_RUMBLE;
    effect.id = device->_EffectId;
    effect.u.rumble.strong_magnitude = magnitude(rumble._LowFrequency);
    effect.u.rumble.weak_magnitude = magnitude(rumble._HighFrequency);

    if(0 > ioctl(device->_FileDescriptor, EVIOCSFF, &effect))
        return false;

    device->_EffectId = effect.id;

    input_event play {};
    play.type = EV_FF;
    play.code = static_cast<uint16_t>(effect.id);
    play.value = 0 == effect.u.rumble.strong_magnitude && 0 == effect.u.rumble.weak_magnitude ? 0 : 1;

    if(static_cast<ssize_t>(sizeof(play)) != write(device->_FileDescriptor, &play, sizeof(play)))
        return false;

    controller->_Rumble = rumble;
    return true;
}