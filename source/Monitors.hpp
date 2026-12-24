#pragma once
#include <cstdint>
#include <string>
#include <vector>
#if defined(TARGET_PLATFORM_WINDOWS)
    #include <Windows.h>
#endif

namespace PlatformBridge
{
    /// @brief How a monitor's picture is turned, as the system's display settings turn it. Flipped is upside down
    enum class MonitorOrientation : uint32_t
    {
        Landscape,
        Portrait,
        LandscapeFlipped,
        PortraitFlipped
    };

    /// @brief One connected monitor, in desktop coordinates (pixels). The origin at the primary monitor is the top-left
    struct MonitorInfo
    {
        std::string _Name {}; //the system's name for it, such as \\.\DISPLAY1 on Windows or DP-1 on X11
        int32_t
            _X { 0 },
            _Y { 0 },
            _Width { 0 },
            _Height { 0 },
            _WorkX { 0 }, //the work area (monitor without the taskbar or panels)
            _WorkY { 0 },
            _WorkWidth { 0 },
            _WorkHeight { 0 },
            _PhysicalWidth { 0 }, //mm across the picture as it is turned now, as the monitor reports it. 0 when unknown
            _PhysicalHeight { 0 }; //mm down the picture. 0 when unknown
        float
            _ScalingFactor { 1.0f },
            _RefreshRate { 0.0f }; //in Hz, 0 when unknown
        MonitorOrientation _Orientation { MonitorOrientation::Landscape };
        bool _IsPrimary { false };
    };

    class Monitors
    {
    public:
        /// @brief Reads the connected monitors anew. Call it after one was added, removed or rearranged
        static void Refresh();

        /// @brief Returns the connected monitors, reading them the first time
        static const std::vector<MonitorInfo>& GetMonitors();

        /// @brief Returns the primary monitor, or the first one when none is marked primary. nullptr when no monitor was found
        static const MonitorInfo* GetPrimaryMonitor();

#if defined(TARGET_PLATFORM_ANDROID) || defined(TARGET_PLATFORM_GAMECUBE)
        /// @brief Tells the one screen's size in pixels and its density (1 for 160 dpi), which the app's Surface knows
        static void SetScreen(const int32_t width, const int32_t height, const float scalingFactor);
#endif

    private:
        Monitors() = default;
        ~Monitors() = default;
        Monitors(const Monitors&) = delete;
        Monitors(Monitors&&) = delete;
        void operator=(const Monitors&) = delete;
        void operator=(Monitors&&) = delete;

#if defined(TARGET_PLATFORM_WINDOWS)
        static BOOL CALLBACK monitorEnumProc(HMONITOR monitor, HDC hdcMonitor, LPRECT monitorRect, LPARAM data);

        /// @brief Reads the monitor's size in mm from its EDID, unturned, for the adapter output named like \\.\DISPLAY1. 0 by 0 when it canot be read
        static void readPhysicalSize(const wchar_t* deviceName, int32_t& width, int32_t& height);
#endif
        static inline std::vector<MonitorInfo> _monitors {};
    };
}