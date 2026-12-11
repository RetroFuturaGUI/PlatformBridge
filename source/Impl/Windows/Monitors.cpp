#include "Monitors.hpp"
#include <SetupAPI.h>
#include <algorithm>
#include <array>
#include <print>
#include <string>
#include <vector>

#pragma comment(lib, "setupapi.lib")

namespace
{
    //A monitor's device name, from the UTF-16 the system gives
    std::string toUtf8(const wchar_t* text)
    {
        const int32_t length { WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr) };

        if(1 >= length)
            return {};

        std::string utf8(static_cast<size_t>(length - 1), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text, -1, utf8.data(), length, nullptr, nullptr);
        return utf8;
    }
}

void PlatformBridge::Monitors::Refresh()
{
    _monitors.clear(); //once per refresh: the callback runs once per monitor

    if(EnumDisplayMonitors(nullptr, nullptr, monitorEnumProc, 0))
        return;

#ifndef NDEBUG
    std::println("Failed to enumerate monitors");
#endif
}

BOOL CALLBACK PlatformBridge::Monitors::monitorEnumProc(HMONITOR monitor, [[maybe_unused]] HDC hdcMonitor, [[maybe_unused]] LPRECT monitorRect, [[maybe_unused]] LPARAM data)
{
    MONITORINFOEXW info {};
    info.cbSize = sizeof(MONITORINFOEXW);

    if(!GetMonitorInfoW(monitor, &info))
        return TRUE; //the next one may still answer

    MonitorInfo monitorInfo
    {
        ._Name = toUtf8(info.szDevice),
        ._X = info.rcMonitor.left,
        ._Y = info.rcMonitor.top,
        ._Width = info.rcMonitor.right - info.rcMonitor.left,
        ._Height = info.rcMonitor.bottom - info.rcMonitor.top,
        ._WorkX = info.rcWork.left,
        ._WorkY = info.rcWork.top,
        ._WorkWidth = info.rcWork.right - info.rcWork.left,
        ._WorkHeight = info.rcWork.bottom - info.rcWork.top,
        ._PhysicalWidth = 0,
        ._PhysicalHeight = 0,
        ._ScalingFactor = 1.0f,
        ._RefreshRate = 0.0f,
        ._Orientation = info.rcMonitor.bottom - info.rcMonitor.top > info.rcMonitor.right - info.rcMonitor.left ? MonitorOrientation::Portrait : MonitorOrientation::Landscape,
        ._IsPrimary = 0 != (info.dwFlags & MONITORINFOF_PRIMARY)
    };

    DEVMODEW devMode {};
    devMode.dmSize = sizeof(DEVMODEW);
    bool isTurned { false }; //by a quarter, so the picture's width runs along the monitor's height

    //The physical mode against the size the process sees: above 1 while a process unaware of DPI is scaled
    if(EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &devMode) && 0 < monitorInfo._Width && 0 < monitorInfo._Height)
    {
        monitorInfo._RefreshRate = static_cast<float>(devMode.dmDisplayFrequency);
        monitorInfo._ScalingFactor = (std::min)(static_cast<float>(devMode.dmPelsWidth) / static_cast<float>(monitorInfo._Width),
                                                static_cast<float>(devMode.dmPelsHeight) / static_cast<float>(monitorInfo._Height));

        //Upside down when turned by half a turn or three quarters. Landscape or portrait by the picture's own shape
        const bool
            isFlipped { DMDO_180 == devMode.dmDisplayOrientation || DMDO_270 == devMode.dmDisplayOrientation },
            isPortrait { monitorInfo._Height > monitorInfo._Width };
        monitorInfo._Orientation = isPortrait ? (isFlipped ? MonitorOrientation::PortraitFlipped : MonitorOrientation::Portrait)
                                              : (isFlipped ? MonitorOrientation::LandscapeFlipped : MonitorOrientation::Landscape);
        isTurned = DMDO_90 == devMode.dmDisplayOrientation || DMDO_270 == devMode.dmDisplayOrientation;
    }

    readPhysicalSize(info.szDevice, monitorInfo._PhysicalWidth, monitorInfo._PhysicalHeight);

    if(isTurned)
        std::swap(monitorInfo._PhysicalWidth, monitorInfo._PhysicalHeight);

    _monitors.push_back(monitorInfo);

#ifndef NDEBUG
    std::println("Found monitor: {0} ({1}x{2} at {3},{4}{5}, {8}x{9} mm), rate: {6}Hz, scaling: {7}%", monitorInfo._Name, monitorInfo._Width, monitorInfo._Height,
                 monitorInfo._X, monitorInfo._Y, monitorInfo._IsPrimary ? ", primary" : "", monitorInfo._RefreshRate,
                 static_cast<int32_t>(monitorInfo._ScalingFactor * 100.0f), monitorInfo._PhysicalWidth, monitorInfo._PhysicalHeight);
#endif
    return TRUE;
}

void PlatformBridge::Monitors::readPhysicalSize(const wchar_t* deviceName, int32_t& width, int32_t& height)
{
    width = 0;
    height = 0;
    DISPLAY_DEVICEW device {};
    device.cb = sizeof(DISPLAY_DEVICEW);

    if(!EnumDisplayDevicesW(deviceName, 0, &device, EDD_GET_DEVICE_INTERFACE_NAME))
        return;

    constexpr GUID monitorInterface { .Data1 = 0xE6F07B5F, .Data2 = 0xEE97, .Data3 = 0x4A90, .Data4 = { 0xB0, 0x76, 0x33, 0xF5, 0x7B, 0xF4, 0xEA, 0xA7 } }; //GUID_DEVINTERFACE_MONITOR.
    HDEVINFO deviceSet { SetupDiGetClassDevsW(&monitorInterface, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE) };

    if(INVALID_HANDLE_VALUE == deviceSet)
        return;

    SP_DEVICE_INTERFACE_DATA interfaceData {};
    interfaceData.cbSize = sizeof(SP_DEVICE_INTERFACE_DATA);
    SP_DEVINFO_DATA deviceData {};
    deviceData.cbSize = sizeof(SP_DEVINFO_DATA);
    std::array<BYTE, 256> edid {};
    DWORD edidSize { static_cast<DWORD>(edid.size()) };
    bool isRead { false };

    if(SetupDiOpenDeviceInterfaceW(deviceSet, device.DeviceID, 0, &interfaceData))
    {
        DWORD detailSize { 0 };
        SetupDiGetDeviceInterfaceDetailW(deviceSet, &interfaceData, nullptr, 0, &detailSize, nullptr);
        std::vector<BYTE> detail(detailSize);

        if(sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W) <= detailSize)
        {
            reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(detail.data())->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);

            if(SetupDiGetDeviceInterfaceDetailW(deviceSet, &interfaceData, reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(detail.data()), detailSize, nullptr, &deviceData))
            {
                const HKEY key { SetupDiOpenDevRegKey(deviceSet, &deviceData, DICS_FLAG_GLOBAL, 0, DIREG_DEV, KEY_READ) };

                if(INVALID_HANDLE_VALUE != key)
                {
                    isRead = ERROR_SUCCESS == RegQueryValueExW(key, L"EDID", nullptr, nullptr, edid.data(), &edidSize);
                    RegCloseKey(key);
                }
            }
        }
    }

    SetupDiDestroyDeviceInfoList(deviceSet);

    //A block starts with 00 FF FF FF FF FF FF 00
    constexpr std::array<BYTE, 8> header { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };

    if(!isRead || 128 > edidSize || !std::equal(header.begin(), header.end(), edid.begin()))
        return;

    //The first detailed timing gives mm; without one, the basic parameters give whole cm
    if(0 != (edid[54] | edid[55]))
    {
        width = edid[66] | ((edid[68] & 0xF0) << 4);
        height = edid[67] | ((edid[68] & 0x0F) << 8);
    }

    if(0 < width && 0 < height)
        return;

    width = edid[21] * 10;
    height = edid[22] * 10;
}

const std::vector<PlatformBridge::MonitorInfo>& PlatformBridge::Monitors::GetMonitors()
{
    if(_monitors.empty())
        Refresh();

    return _monitors;
}

const PlatformBridge::MonitorInfo* PlatformBridge::Monitors::GetPrimaryMonitor()
{
    const std::vector<MonitorInfo>& monitors { GetMonitors() };

    for(const MonitorInfo& monitor : monitors)
    {
        if(monitor._IsPrimary)
            return &monitor;
    }

    return monitors.empty() ? nullptr : &monitors.front();
}