#include "Controllers.hpp"
#include <cstddef>
#define NOMINMAX //std::min and std::max, not Windows.h's macros.
#include <Windows.h>
#include <Xinput.h>
#include <SetupAPI.h>
#include <hidsdi.h>
#include <chrono>
#include <cmath>
#include <deque>
#include <format>
#include <initializer_list>
#include <memory>
#include <span>
#include <string_view>

#pragma comment(lib, "setupapi.lib")
#pragma comment(lib, "hid.lib")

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

    //Wii Remotes are HID devices, paired with the system's Bluetooth. They're sent output reports and answer with input
    //reports, as WiiBrew describes them, and are looked for with the XInput slots.
    constexpr uint16_t
        NintendoVendorId { 0x057E },
        WiiRemoteProductId { 0x0306 },
        WiiRemotePlusProductId { 0x0330 };
    constexpr uint8_t
        RumbleReport { 0x10 },
        LedsReport { 0x11 },
        ReportModeReport { 0x12 },
        CameraClockReport { 0x13 },
        StatusRequestReport { 0x15 },
        WriteMemoryReport { 0x16 },
        ReadMemoryReport { 0x17 },
        CameraEnableReport { 0x1A },
        StatusReport { 0x20 },
        MemoryDataReport { 0x21 },
        AcknowledgeReport { 0x22 },
        CameraReport { 0x33 }, //buttons, acceleration and 12 bytes of the camera, with each dot's size.
        CameraExtensionReport { 0x37 }, //buttons, acceleration, 10 bytes of the camera without sizes and 6 of the extension.
        RegisterSpace { 0x04 }, //a memory request's flag for the registers instead of the EEPROM.
        ContinuousReporting { 0x04 }, //a report mode's flag to send reports all the time, not only on a change.
        CameraBasicMode { 0x01 },
        CameraExtendedMode { 0x03 };
    constexpr std::size_t WiiReportSize { 22 };
    constexpr std::chrono::milliseconds
        WiiReplyTimeout { 250 }, //a request whose answer doesn't come in this time is given up, and the next one sent.
        WiiWriteTimeout { 100 };
    constexpr std::chrono::seconds
        WiiStatusInterval { 30 }, //how often the battery is asked for.
        MotionPlusCheckInterval { 3 }; //how often a Wii Remote without a MotionPlus is checked for one plugged in since.
    constexpr float
        MotionPlusSlowCountsPerDegree { 16.12f }, //per degree per second from 8192, still. Turned slowly, it reads up to about 500 degrees per second.
        MotionPlusFastCountsPerDegree { 3.63f }, //turned fast, up to about 2000.
        FullBatteryLevel { 200.0f }, //the status report's battery byte of a new battery
        WiiLongestTurnTime { 1.0f }; //seconds of a frame a Wii Remote's turn counts over at most, should its reports stop
    constexpr uint32_t StillReportCount { 100 }; //about a second of reports, over which the MotionPlus' readings at rest are taken as its zero.
    constexpr int32_t
        StillTurningSpread { 48 }, //the most a MotionPlus axis' reading may wander over a still second. About 3 degrees per second.
        StillAccelerationSpread { 8 }; //the same for an accelerometer axis. About 0.08 g.

    /// @brief An output report waiting to be sent.
    struct WiiRequest
    {
        std::array<uint8_t, WiiReportSize> _Report {};
        uint8_t _Reply { 0 }; //the input report that answers it, 0 when none does.
    };

    /// @brief Where a check for a MotionPlus has got to. It is first looked for where it waits switched off, then where it
    ///        sits once switched on, in case it still is from before.
    enum class MotionPlusCheck : uint8_t
    {
        None,
        ReadingInactive,
        ReadingActive
    };

    /// @brief The lowest, highest and summed raw readings over the reports of a second. Each MotionPlus differs from 8192 at
    ///        rest, so when the readings stayed within a few counts, their mean is that one's zero.
    struct StillnessCheck
    {
        std::array<int32_t, 3>
            _TurningMinimum {},
            _TurningMaximum {},
            _AccelerationMinimum {},
            _AccelerationMaximum {};
        std::array<float, 3> _TurningSum {};
        uint32_t _ReportCount { 0 };
    };

    /// @brief An opened Wii Remote: its file, the read waiting on it and the requests not yet sent.
    struct WiiRemoteDevice
    {
        uint32_t _Id { 0 };
        std::wstring _Path {};
        HANDLE
            _Handle { INVALID_HANDLE_VALUE },
            _ReadEvent { nullptr },
            _WriteEvent { nullptr };
        OVERLAPPED _Read {};
        std::vector<uint8_t> _ReadBuffer {};
        std::size_t _OutputSize { WiiReportSize };
        std::deque<WiiRequest> _Requests {};
        uint8_t
            _AwaitedReply { 0 },
            _CameraMode { 0 }; //0 until the camera is set up.
        MotionPlusCheck _MotionPlusCheck { MotionPlusCheck::None };
        bool
            _IsReadPending { false },
            _IsRumbling { false },
            _HasExtension { false };
        std::array<uint16_t, 3>
            _AccelerationZero { 512, 512, 512 }, //until the Wii Remote's own calibration is read.
            _AccelerationGravity { 616, 616, 616 },
            _RawAcceleration {}; //of the last report.
        std::array<float, 3> _MotionPlusZero { 8192.0f, 8192.0f, 8192.0f }; //X, Y, Z. Taken anew whenever the Wii Remote lies still.
        StillnessCheck _Stillness {};
        PlatformBridge::WiiRemoteVector _AngularVelocitySum {}; //of this frame's reports, for the turn since the frame before.
        uint32_t _MotionReportCount { 0 };
        std::chrono::steady_clock::time_point
            _RequestSentAt {},
            _LastStatusRequest {},
            _LastMotionPlusCheck {},
            _LastFrame {};

        WiiRemoteDevice() = default;
        WiiRemoteDevice(const WiiRemoteDevice&) = delete;
        void operator=(const WiiRemoteDevice&) = delete;

        ~WiiRemoteDevice()
        {
            //The read must end before the buffer and the OVERLAPPED it writes to go away.
            if(_IsReadPending)
            {
                CancelIoEx(_Handle, &_Read);
                DWORD size { 0 };
                GetOverlappedResult(_Handle, &_Read, &size, TRUE);
            }

            if(INVALID_HANDLE_VALUE != _Handle)
                CloseHandle(_Handle);

            if(_ReadEvent)
                CloseHandle(_ReadEvent);

            if(_WriteEvent)
                CloseHandle(_WriteEvent);
        }
    };

    std::vector<std::unique_ptr<WiiRemoteDevice>> wiiRemoteDevices {};
    std::vector<std::wstring> otherHidPaths {}; //HID devices found not to be Wii Remotes, so they aren't opened again.

    WiiRemoteDevice* findWiiRemoteDevice(const uint32_t id)
    {
        const auto found { std::ranges::find(wiiRemoteDevices, id, [](const std::unique_ptr<WiiRemoteDevice>& device) { return device->_Id; }) };
        return wiiRemoteDevices.end() == found ? nullptr : found->get();
    }

    WiiRequest wiiReport(const std::initializer_list<uint8_t> bytes, const uint8_t reply)
    {
        WiiRequest request { ._Report = {}, ._Reply = reply };
        std::ranges::copy(bytes, request._Report.begin());
        return request;
    }

    WiiRequest writeWiiRegister(const uint32_t address, const std::initializer_list<uint8_t> data)
    {
        WiiRequest request
        {
            ._Report { WriteMemoryReport, RegisterSpace, static_cast<uint8_t>(address >> 16), static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address), static_cast<uint8_t>(data.size()) },
            ._Reply = AcknowledgeReport
        };
        std::ranges::copy(data, request._Report.begin() + 6);
        return request;
    }

    WiiRequest readWiiMemory(const uint32_t address, const uint16_t size, const bool isRegister)
    {
        return wiiReport({ ReadMemoryReport, isRegister ? RegisterSpace : uint8_t { 0 }, static_cast<uint8_t>(address >> 16), static_cast<uint8_t>(address >> 8),
            static_cast<uint8_t>(address), static_cast<uint8_t>(size >> 8), static_cast<uint8_t>(size) }, MemoryDataReport);
    }

    /// @brief Sends an output report at once, with the rumble as it is. The Microsoft stack takes most Wii Remotes' reports
    ///        through WriteFile, the rest through HidD_SetOutputReport.
    bool writeWiiReport(WiiRemoteDevice& device, const std::array<uint8_t, WiiReportSize>& report)
    {
        std::array<uint8_t, WiiReportSize> buffer { report };
        buffer[1] = static_cast<uint8_t>((buffer[1] & 0xFE) | (device._IsRumbling ? 1 : 0)); //every report carries the rumble.
        const DWORD size { static_cast<DWORD>(std::min(device._OutputSize, WiiReportSize)) };

        OVERLAPPED write {};
        write.hEvent = device._WriteEvent;
        ResetEvent(device._WriteEvent);
        DWORD written { 0 };

        if(WriteFile(device._Handle, buffer.data(), size, &written, &write))
            return true;

        if(ERROR_IO_PENDING == GetLastError())
        {
            if(WAIT_OBJECT_0 == WaitForSingleObject(device._WriteEvent, static_cast<DWORD>(WiiWriteTimeout.count())) && GetOverlappedResult(device._Handle, &write, &written, FALSE))
                return true;

            CancelIoEx(device._Handle, &write);
            GetOverlappedResult(device._Handle, &write, &written, TRUE);
        }

        return FALSE != HidD_SetOutputReport(device._Handle, buffer.data(), size);
    }

    /// @brief Sends the waiting requests in order. One that expects an answer holds back the next until the answer came, or
    ///        until it is given up.
    void sendWiiRequests(WiiRemoteDevice& device, const std::chrono::steady_clock::time_point now)
    {
        while(!device._Requests.empty())
        {
            if(0 != device._AwaitedReply && now - device._RequestSentAt < WiiReplyTimeout)
                return;

            const WiiRequest request { device._Requests.front() };
            device._Requests.pop_front();
            device._AwaitedReply = writeWiiReport(device, request._Report) ? request._Reply : uint8_t { 0 };
            device._RequestSentAt = now;
        }
    }

    void queueWiiReportMode(WiiRemoteDevice& device)
    {
        device._Requests.push_back(wiiReport({ ReportModeReport, ContinuousReporting, CameraBasicMode == device._CameraMode ? CameraExtensionReport : CameraReport }, 0));
    }

    /// @brief Turns the camera on in the mode the report needs. With a MotionPlus, the report has room for the dots without
    ///        their sizes only.
    void queueWiiCameraSetUp(WiiRemoteDevice& device, const bool hasMotionPlus)
    {
        const uint8_t mode { hasMotionPlus ? CameraBasicMode : CameraExtendedMode };

        if(mode == device._CameraMode)
            return;

        device._CameraMode = mode;
        device._Requests.push_back(wiiReport({ CameraClockReport, 0x04 }, 0));
        device._Requests.push_back(wiiReport({ CameraEnableReport, 0x04 }, 0));
        device._Requests.push_back(writeWiiRegister(0xB00030, { 0x08 }));
        device._Requests.push_back(writeWiiRegister(0xB00000, { 0x02, 0x00, 0x00, 0x71, 0x01, 0x00, 0xAA, 0x00, 0x64 })); //sensitivity.
        device._Requests.push_back(writeWiiRegister(0xB0001A, { 0x63, 0x03 }));
        device._Requests.push_back(writeWiiRegister(0xB00033, { mode }));
        device._Requests.push_back(writeWiiRegister(0xB00030, { 0x08 }));
        queueWiiReportMode(device);
    }

    void queueMotionPlusCheck(WiiRemoteDevice& device, const std::chrono::steady_clock::time_point now)
    {
        device._LastMotionPlusCheck = now;
        device._MotionPlusCheck = MotionPlusCheck::ReadingInactive;
        device._Requests.push_back(writeWiiRegister(0xA600F0, { 0x55 }));
        device._Requests.push_back(readWiiMemory(0xA600FA, 6, true)); //its id.
    }

    void queueWiiSetUp(WiiRemoteDevice& device, const uint32_t playerNumber, const std::chrono::steady_clock::time_point now)
    {
        const uint8_t leds { 1 <= playerNumber && 4 >= playerNumber ? static_cast<uint8_t>(0x10 << (playerNumber - 1)) : uint8_t { 0 } };
        device._Requests.push_back(wiiReport({ LedsReport, leds }, 0));
        device._Requests.push_back(readWiiMemory(0x0016, 10, false)); //the accelerometer's calibration.
        device._LastStatusRequest = now;
        device._LastFrame = now;
        queueMotionPlusCheck(device, now);
    }

    /// @brief Opens the HID device if it is a Wii Remote that answers. nullptr for one switched off, as for any other device.
    std::unique_ptr<WiiRemoteDevice> openWiiRemote(const std::wstring& path, uint16_t& productId)
    {
        HANDLE probe { CreateFileW(path.c_str(), 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr) };

        if(INVALID_HANDLE_VALUE == probe)
            return nullptr;

        HIDD_ATTRIBUTES attributes { .Size = sizeof(HIDD_ATTRIBUTES), .VendorID = 0, .ProductID = 0, .VersionNumber = 0 };
        const bool hasAttributes { FALSE != HidD_GetAttributes(probe, &attributes) };
        CloseHandle(probe);
        productId = hasAttributes && NintendoVendorId == attributes.VendorID ? attributes.ProductID : uint16_t { 0 };

        if(WiiRemoteProductId != productId && WiiRemotePlusProductId != productId)
            return nullptr;

        auto device { std::make_unique<WiiRemoteDevice>() };
        device->_Path = path;
        device->_Handle = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_OVERLAPPED, nullptr);

        if(INVALID_HANDLE_VALUE == device->_Handle)
            return nullptr;

        std::size_t inputSize { WiiReportSize };
        PHIDP_PREPARSED_DATA preparsedData { nullptr };

        if(HidD_GetPreparsedData(device->_Handle, &preparsedData))
        {
            HIDP_CAPS capabilities {};

            if(HIDP_STATUS_SUCCESS == HidP_GetCaps(preparsedData, &capabilities))
            {
                inputSize = std::max<std::size_t>(capabilities.InputReportByteLength, WiiReportSize);
                device->_OutputSize = capabilities.OutputReportByteLength;
            }

            HidD_FreePreparsedData(preparsedData);
        }

        device->_ReadBuffer.resize(inputSize);
        device->_ReadEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        device->_WriteEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        device->_Read.hEvent = device->_ReadEvent;
        HidD_SetNumInputBuffers(device->_Handle, 128); //so a slow frame loses no reports.

        //A Wii Remote paired but switched off may still be listed. Writing to it fails.
        if(!writeWiiReport(*device, wiiReport({ StatusRequestReport, 0x00 }, StatusReport)._Report))
            return nullptr;

        return device;
    }

    /// @brief Opens the Wii Remotes connected since the last look, and notes every other HID device so it isn't opened again.
    std::vector<std::pair<std::unique_ptr<WiiRemoteDevice>, uint16_t>> findNewWiiRemotes()
    {
        std::vector<std::pair<std::unique_ptr<WiiRemoteDevice>, uint16_t>> found {};
        GUID hidGuid {};
        HidD_GetHidGuid(&hidGuid);
        HDEVINFO deviceSet { SetupDiGetClassDevsW(&hidGuid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE) };

        if(INVALID_HANDLE_VALUE == deviceSet)
            return found;

        SP_DEVICE_INTERFACE_DATA interfaceData { .cbSize = sizeof(SP_DEVICE_INTERFACE_DATA), .InterfaceClassGuid = {}, .Flags = 0, .Reserved = 0 };

        for(DWORD index { 0 }; SetupDiEnumDeviceInterfaces(deviceSet, nullptr, &hidGuid, index, &interfaceData); ++index)
        {
            DWORD detailSize { 0 };
            SetupDiGetDeviceInterfaceDetailW(deviceSet, &interfaceData, nullptr, 0, &detailSize, nullptr);

            if(0 == detailSize)
                continue;

            std::vector<DWORD> detailBuffer((detailSize + sizeof(DWORD) - 1) / sizeof(DWORD)); //DWORDs, so the detail's cbSize is aligned.
            auto* detail { reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(detailBuffer.data()) };
            detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);

            if(!SetupDiGetDeviceInterfaceDetailW(deviceSet, &interfaceData, detail, detailSize, nullptr, nullptr))
                continue;

            const std::wstring path { detail->DevicePath };

            if(std::ranges::contains(otherHidPaths, path))
                continue;

            if(std::ranges::any_of(wiiRemoteDevices, [&path](const std::unique_ptr<WiiRemoteDevice>& device) { return path == device->_Path; }))
                continue;

            uint16_t productId { 0 };
            std::unique_ptr<WiiRemoteDevice> device { openWiiRemote(path, productId) };

            if(device)
                found.emplace_back(std::move(device), productId);
            else if(WiiRemoteProductId != productId && WiiRemotePlusProductId != productId)
                otherHidPaths.push_back(path); //a Wii Remote switched off is tried again on the next look.
        }

        SetupDiDestroyDeviceInfoList(deviceSet);
        return found;
    }

    PlatformBridge::ControllerBattery wiiBattery(const uint8_t level)
    {
        const float share { static_cast<float>(level) / FullBatteryLevel };

        if(0.75f <= share)
            return PlatformBridge::ControllerBattery::Full;

        if(0.4f <= share)
            return PlatformBridge::ControllerBattery::Medium;

        if(0.1f <= share)
            return PlatformBridge::ControllerBattery::Low;

        return PlatformBridge::ControllerBattery::Empty;
    }

    void readWiiButtons(PlatformBridge::WiiRemote& wiiRemote, const uint8_t first, const uint8_t second)
    {
        using PlatformBridge::WiiRemoteButton;

        constexpr std::array<std::pair<uint32_t, WiiRemoteButton>, 11> ButtonMasks //the first byte's bits, then the second's shifted up by 8.
        {{
            { 0x0001, WiiRemoteButton::DirectionalPadLeft },
            { 0x0002, WiiRemoteButton::DirectionalPadRight },
            { 0x0004, WiiRemoteButton::DirectionalPadDown },
            { 0x0008, WiiRemoteButton::DirectionalPadUp },
            { 0x0010, WiiRemoteButton::Plus },
            { 0x0100, WiiRemoteButton::Two },
            { 0x0200, WiiRemoteButton::One },
            { 0x0400, WiiRemoteButton::B },
            { 0x0800, WiiRemoteButton::A },
            { 0x1000, WiiRemoteButton::Minus },
            { 0x8000, WiiRemoteButton::Home }
        }};

        const uint32_t bits { static_cast<uint32_t>(first | (second << 8)) };
        uint32_t buttons { 0 };

        for(const auto& [mask, button] : ButtonMasks)
        {
            if(0 != (bits & mask))
                buttons |= 1u << static_cast<uint32_t>(button);
        }

        wiiRemote._Buttons = buttons;
    }

    /// @brief The acceleration from a report's buttons and acceleration bytes. X has two more bits in the first button byte, Y
    ///        and Z one each in the second.
    void readWiiAcceleration(WiiRemoteDevice& device, PlatformBridge::WiiRemote& wiiRemote, const std::span<const uint8_t> report)
    {
        const std::array<uint16_t, 3>& raw { device._RawAcceleration };
        device._RawAcceleration =
        {
            static_cast<uint16_t>((report[3] << 2) | ((report[1] >> 5) & 0x03)),
            static_cast<uint16_t>((report[4] << 2) | ((report[2] >> 4) & 0x02)),
            static_cast<uint16_t>((report[5] << 2) | ((report[2] >> 5) & 0x02))
        };

        const auto inG = [&](const std::size_t axis)
        {
            return static_cast<float>(raw[axis] - device._AccelerationZero[axis]) / static_cast<float>(device._AccelerationGravity[axis] - device._AccelerationZero[axis]);
        };

        wiiRemote._Acceleration = { ._X = -inG(0), ._Y = -inG(1), ._Z = inG(2) }; //the accelerometer counts x toward the left side and y toward the back.
    }

    PlatformBridge::WiiRemoteInfraredDot infraredDot(const uint16_t x, const uint16_t y, const uint8_t size, const bool hasSize)
    {
        if(1023 == x && 1023 == y) //no dot.
            return {};

        return
        {
            ._X = static_cast<float>(x) / 1023.0f,
            ._Y = 1.0f - static_cast<float>(y) / 767.0f, //the camera counts y from the top. With a sensor bar below the screen, its dots showed above the middle
            ._Size = hasSize ? static_cast<float>(size) / 15.0f : 0.0f,
            ._IsSeen = true
        };
    }

    /// @brief The dots in 12 bytes, 3 per dot with its size.
    void readExtendedCamera(PlatformBridge::WiiRemote& wiiRemote, const std::span<const uint8_t> camera)
    {
        for(size_t index { 0 }; 4 > index; ++index)
        {
            const std::span<const uint8_t> dot { camera.subspan(index * 3, 3) };
            wiiRemote._InfraredDots[index] = infraredDot(static_cast<uint16_t>(dot[0] | ((dot[2] >> 4) & 0x03) << 8),
                static_cast<uint16_t>(dot[1] | ((dot[2] >> 6) & 0x03) << 8), dot[2] & 0x0F, true);
        }
    }

    /// @brief The dots in 10 bytes, 5 per pair of dots without their sizes.
    void readBasicCamera(PlatformBridge::WiiRemote& wiiRemote, const std::span<const uint8_t> camera)
    {
        for(size_t pair { 0 }; 2 > pair; ++pair)
        {
            const std::span<const uint8_t> dots { camera.subspan(pair * 5, 5) };
            wiiRemote._InfraredDots[pair * 2] = infraredDot(static_cast<uint16_t>(dots[0] | ((dots[2] >> 4) & 0x03) << 8),
                static_cast<uint16_t>(dots[1] | ((dots[2] >> 6) & 0x03) << 8), 0, false);
            wiiRemote._InfraredDots[pair * 2 + 1] = infraredDot(static_cast<uint16_t>(dots[3] | (dots[2] & 0x03) << 8),
                static_cast<uint16_t>(dots[4] | ((dots[2] >> 2) & 0x03) << 8), 0, false);
        }
    }

    /// @brief Adds a report's raw readings to the stillness check. After a second of reports in slow mode that stayed within a
    ///        few counts, the MotionPlus' mean readings become its zero.
    void checkStillness(WiiRemoteDevice& device, const std::array<int32_t, 3>& turning, const bool isSlow)
    {
        StillnessCheck& check { device._Stillness };

        if(!isSlow)
        {
            check._ReportCount = 0;
            return;
        }

        if(0 == check._ReportCount)
        {
            check._TurningMinimum = check._TurningMaximum = turning;
            check._TurningSum = {};

            for(size_t axis { 0 }; 3 > axis; ++axis)
                check._AccelerationMinimum[axis] = check._AccelerationMaximum[axis] = device._RawAcceleration[axis];
        }

        bool isStill { true };

        for(size_t axis { 0 }; 3 > axis; ++axis)
        {
            check._TurningMinimum[axis] = std::min(check._TurningMinimum[axis], turning[axis]);
            check._TurningMaximum[axis] = std::max(check._TurningMaximum[axis], turning[axis]);
            check._AccelerationMinimum[axis] = std::min<int32_t>(check._AccelerationMinimum[axis], device._RawAcceleration[axis]);
            check._AccelerationMaximum[axis] = std::max<int32_t>(check._AccelerationMaximum[axis], device._RawAcceleration[axis]);
            check._TurningSum[axis] += static_cast<float>(turning[axis]);
            isStill = isStill && StillTurningSpread >= check._TurningMaximum[axis] - check._TurningMinimum[axis]
                && StillAccelerationSpread >= check._AccelerationMaximum[axis] - check._AccelerationMinimum[axis];
        }

        if(!isStill)
        {
            check._ReportCount = 0;
            return;
        }

        if(StillReportCount > ++check._ReportCount)
            return;

        for(size_t axis { 0 }; 3 > axis; ++axis)
            device._MotionPlusZero[axis] = check._TurningSum[axis] / static_cast<float>(check._ReportCount);

        check._ReportCount = 0;
    }

    /// @brief The MotionPlus' turn from the extension's 6 bytes: yaw, roll and pitch, each 14 bits, and whether each was
    ///        measured in slow mode.
    void readMotionPlus(WiiRemoteDevice& device, PlatformBridge::WiiRemote& wiiRemote, const std::span<const uint8_t> extension)
    {
        if(0 == (extension[5] & 0x02)) //not the MotionPlus' own data.
            return;

        const std::array<int32_t, 3> raw //X (pitch), Y (roll), Z (yaw).
        {
            extension[2] | ((extension[5] >> 2) << 8),
            extension[1] | ((extension[4] >> 2) << 8),
            extension[0] | ((extension[3] >> 2) << 8)
        };
        const std::array<bool, 3> isSlow { 0 != (extension[3] & 0x01), 0 != (extension[4] & 0x02), 0 != (extension[3] & 0x02) };
        checkStillness(device, raw, isSlow[0] && isSlow[1] && isSlow[2]);

        const auto degreesPerSecond = [&](const std::size_t axis)
        {
            return (static_cast<float>(raw[axis]) - device._MotionPlusZero[axis]) / (isSlow[axis] ? MotionPlusSlowCountsPerDegree : MotionPlusFastCountsPerDegree);
        };

        wiiRemote._AngularVelocity = { ._X = -degreesPerSecond(0), ._Y = -degreesPerSecond(1), ._Z = degreesPerSecond(2) }; //like the accelerometer, it counts x toward the left side and y toward the back.

        device._AngularVelocitySum._X += wiiRemote._AngularVelocity._X;
        device._AngularVelocitySum._Y += wiiRemote._AngularVelocity._Y;
        device._AngularVelocitySum._Z += wiiRemote._AngularVelocity._Z;
        ++device._MotionReportCount;
    }

    void readMemoryData(WiiRemoteDevice& device, PlatformBridge::WiiRemote& wiiRemote, const std::span<const uint8_t> report, const std::chrono::steady_clock::time_point now)
    {
        const uint16_t address { static_cast<uint16_t>((report[4] << 8) | report[5]) }; //its lowest 16 bits.
        const bool isError { 0 != (report[3] & 0x0F) };
        const std::span<const uint8_t> data { report.subspan(6, 16) };

        if(0x0016 == address)
        {
            if(isError)
                return;

            const std::array<uint16_t, 3>
                zero
                {
                    static_cast<uint16_t>((data[0] << 2) | ((data[3] >> 4) & 0x03)),
                    static_cast<uint16_t>((data[1] << 2) | ((data[3] >> 2) & 0x03)),
                    static_cast<uint16_t>((data[2] << 2) | (data[3] & 0x03))
                },
                gravity
                {
                    static_cast<uint16_t>((data[4] << 2) | ((data[7] >> 4) & 0x03)),
                    static_cast<uint16_t>((data[5] << 2) | ((data[7] >> 2) & 0x03)),
                    static_cast<uint16_t>((data[6] << 2) | (data[7] & 0x03))
                };

            //A blank calibration would divide by zero, so the defaults stay.
            if(std::ranges::equal(zero, gravity, std::ranges::less {}))
            {
                device._AccelerationZero = zero;
                device._AccelerationGravity = gravity;
            }

            return;
        }

        if(0x00FA != address)
            return;

        if(MotionPlusCheck::ReadingInactive == device._MotionPlusCheck)
        {
            if(!isError && 0xA6 == data[2] && 0x20 == data[3] && 0x05 == data[5])
            {
                device._MotionPlusCheck = MotionPlusCheck::None;
                device._Requests.push_back(writeWiiRegister(0xA600FE, { 0x04 })); //switches it on, as the extension.
                wiiRemote._HasMotionPlus = true;
                queueWiiCameraSetUp(device, true);
                return;
            }

            device._MotionPlusCheck = MotionPlusCheck::ReadingActive;
            device._Requests.push_back(readWiiMemory(0xA400FA, 6, true));
            return;
        }

        if(MotionPlusCheck::ReadingActive != device._MotionPlusCheck)
            return;

        device._MotionPlusCheck = MotionPlusCheck::None;
        device._LastMotionPlusCheck = now;
        wiiRemote._HasMotionPlus = !isError && 0xA4 == data[2] && 0x20 == data[3] && 0x04 == data[4] && 0x05 == data[5];
        queueWiiCameraSetUp(device, wiiRemote._HasMotionPlus);
    }

    /// @brief A status report comes when asked for, and by itself when an extension is plugged in or out. The Wii Remote then
    ///        stops sending until its report mode is set again.
    void readStatus(WiiRemoteDevice& device, PlatformBridge::WiiRemote& wiiRemote, PlatformBridge::Controller& controller, const std::span<const uint8_t> report, const std::chrono::steady_clock::time_point now)
    {
        controller._Battery = wiiBattery(report[6]);
        const bool hasExtension { 0 != (report[3] & 0x02) };

        if(hasExtension != device._HasExtension)
        {
            device._HasExtension = hasExtension;

            if(!hasExtension && wiiRemote._HasMotionPlus)
            {
                wiiRemote._HasMotionPlus = false;
                wiiRemote._AngularVelocity = {};
                queueWiiCameraSetUp(device, false);
            }
            else if(hasExtension && !wiiRemote._HasMotionPlus && MotionPlusCheck::None == device._MotionPlusCheck)
                queueMotionPlusCheck(device, now);
        }

        queueWiiReportMode(device);
    }

    void readWiiReport(WiiRemoteDevice& device, PlatformBridge::WiiRemote& wiiRemote, PlatformBridge::Controller& controller, const std::span<const uint8_t> report, const std::chrono::steady_clock::time_point now)
    {
        if(WiiReportSize > report.size())
            return;

        const uint8_t id { report[0] };

        if(id == device._AwaitedReply)
            device._AwaitedReply = 0;

        if(StatusReport <= id && CameraExtensionReport >= id) //every input report starts with the buttons.
            readWiiButtons(wiiRemote, report[1], report[2]);

        switch(id)
        {
            case StatusReport:
                readStatus(device, wiiRemote, controller, report, now);
            break;
            case MemoryDataReport:
                readMemoryData(device, wiiRemote, report, now);
            break;
            case CameraReport:
                readWiiAcceleration(device, wiiRemote, report);
                readExtendedCamera(wiiRemote, report.subspan(6, 12));
            break;
            case CameraExtensionReport:
                readWiiAcceleration(device, wiiRemote, report);
                readBasicCamera(wiiRemote, report.subspan(6, 10));

                if(wiiRemote._HasMotionPlus)
                    readMotionPlus(device, wiiRemote, report.subspan(16, 6));
            break;
            default:
            break;
        }
    }

    /// @brief Takes every report that arrived since the frame before, sends what is waiting, and works out the turn since the
    ///        frame before. Returns false once the Wii Remote is gone.
    bool readWiiRemote(WiiRemoteDevice& device, PlatformBridge::WiiRemote& wiiRemote, PlatformBridge::Controller& controller, const std::chrono::steady_clock::time_point now)
    {
        device._AngularVelocitySum = {};
        device._MotionReportCount = 0;

        for(size_t count { 0 }; 256 > count; ++count) //at most, so a flood of reports can't hold up the frame
        {
            DWORD size { 0 };

            if(device._IsReadPending)
            {
                if(!GetOverlappedResult(device._Handle, &device._Read, &size, FALSE))
                {
                    if(ERROR_IO_INCOMPLETE != GetLastError())
                        return false;

                    break;
                }

                device._IsReadPending = false;
            }
            else
            {
                ResetEvent(device._ReadEvent);

                if(!ReadFile(device._Handle, device._ReadBuffer.data(), static_cast<DWORD>(device._ReadBuffer.size()), &size, &device._Read))
                {
                    if(ERROR_IO_PENDING != GetLastError())
                        return false;

                    device._IsReadPending = true;
                    continue;
                }
            }

            readWiiReport(device, wiiRemote, controller, std::span<const uint8_t>(device._ReadBuffer.data(), size), now);
        }

        //The mean of this frame's turning speeds over the time since the frame before. Without a report this frame, the last speed holds.
        //Up to a second, as a program in the background may get its frames slowly and a turn cut short is lost for good
        const float seconds { std::min(std::chrono::duration<float>(now - device._LastFrame).count(), WiiLongestTurnTime) };
        device._LastFrame = now;
        PlatformBridge::WiiRemoteVector velocity { wiiRemote._AngularVelocity };

        if(0 != device._MotionReportCount)
        {
            const float count { static_cast<float>(device._MotionReportCount) };
            velocity = { ._X = device._AngularVelocitySum._X / count, ._Y = device._AngularVelocitySum._Y / count, ._Z = device._AngularVelocitySum._Z / count };
        }

        wiiRemote._Turned = { ._X = velocity._X * seconds, ._Y = velocity._Y * seconds, ._Z = velocity._Z * seconds };

        if(now - device._LastStatusRequest >= WiiStatusInterval)
        {
            device._LastStatusRequest = now;
            device._Requests.push_back(wiiReport({ StatusRequestReport, 0x00 }, StatusReport));
        }

        if(!wiiRemote._HasMotionPlus && MotionPlusCheck::None == device._MotionPlusCheck && now - device._LastMotionPlusCheck >= MotionPlusCheckInterval)
            queueMotionPlusCheck(device, now);

        sendWiiRequests(device, now);
        return true;
    }
}

void PlatformBridge::Controllers::NewFrame()
{
    for(Controller& controller : _controllers)
        controller._PreviousButtons = controller._Buttons;

    for(WiiRemote& wiiRemote : _wiiRemotes)
        wiiRemote._PreviousButtons = wiiRemote._Buttons;

    const std::chrono::steady_clock::time_point now { std::chrono::steady_clock::now() };
    const bool isSlotCheck { now - lastSlotCheck >= SlotCheckInterval };

    if(isSlotCheck)
    {
        lastSlotCheck = now;

        for(auto& [device, productId] : findNewWiiRemotes())
        {
            //Each Wii Remote takes the lowest player number no other one has, which its LEDs show.
            uint32_t playerNumber { 1 };

            while(std::ranges::any_of(_wiiRemotes, [playerNumber](const WiiRemote& wiiRemote) { const Controller* controller { findController(wiiRemote._Id) }; return controller && playerNumber == controller->_PlayerNumber; }))
                ++playerNumber;

            device->_Id = addWiiRemote(Controller
            {
                ._Id = 0,
                ._PlayerNumber = playerNumber,
                ._Name = std::format("{} {}", WiiRemotePlusProductId == productId ? "Wii Remote Plus" : "Wii Remote", playerNumber),
                ._VendorId = NintendoVendorId,
                ._ProductId = productId,
                ._Kind = ControllerKind::WiiRemote,
                ._Features = ControllerFeatures::Rumble | ControllerFeatures::Battery,
                ._Battery = ControllerBattery::Unknown,
                ._Buttons = 0,
                ._PreviousButtons = 0,
                ._Axes = {},
                ._Rumble = {}
            })._Id;
            queueWiiSetUp(*device, playerNumber, now);
            wiiRemoteDevices.push_back(std::move(device));
        }
    }

    for(auto device = wiiRemoteDevices.begin(); wiiRemoteDevices.end() != device;)
    {
        const uint32_t id { (*device)->_Id };
        Controller* controller { findController(id) };
        WiiRemote* wiiRemote { findWiiRemote(id) };

        if(controller && wiiRemote && readWiiRemote(**device, *wiiRemote, *controller, now))
        {
            ++device;
            continue;
        }

        removeController(id);
        device = wiiRemoteDevices.erase(device);
    }

    loadXInput();

    if(!xinput._GetState)
        return;

    for(DWORD slot { 0 }; XUSER_MAX_COUNT > slot; ++slot)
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
    _wiiRemotes.clear();
    wiiRemoteDevices.clear();
    otherHidPaths.clear();
    slotIds = {};
}

bool PlatformBridge::Controllers::SetRumble(const uint32_t id, const ControllerRumble& rumble)
{
    Controller* controller { findController(id) };

    if(!controller)
        return false;

    //A Wii Remote's one motor runs while either strength is above 0.
    if(ControllerKind::WiiRemote == controller->_Kind)
    {
        WiiRemoteDevice* device { findWiiRemoteDevice(id) };

        if(!device)
            return false;

        device->_IsRumbling = 0.0f < rumble._LowFrequency || 0.0f < rumble._HighFrequency;

        if(!writeWiiReport(*device, wiiReport({ RumbleReport, 0x00 }, 0)._Report))
            return false;

        controller->_Rumble = rumble;
        return true;
    }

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