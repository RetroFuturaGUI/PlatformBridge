// Android and the GameCube have one screen, which the program measures and hands over through SetScreen
#include "Monitors.hpp"

void PlatformBridge::Monitors::Refresh()
{
}

const std::vector<PlatformBridge::MonitorInfo>& PlatformBridge::Monitors::GetMonitors()
{
    return _monitors;
}

const PlatformBridge::MonitorInfo* PlatformBridge::Monitors::GetPrimaryMonitor()
{
    if(_monitors.empty())
        return nullptr;

    return &_monitors.front();
}

void PlatformBridge::Monitors::SetScreen(const int32_t width, const int32_t height, const float scalingFactor)
{
    _monitors.assign(1, MonitorInfo
    {
        ._Name = "Screen",
        ._X = 0,
        ._Y = 0,
        ._Width = width,
        ._Height = height,
        ._WorkX = 0,
        ._WorkY = 0,
        ._WorkWidth = width,
        ._WorkHeight = height,
        ._PhysicalWidth = 0,
        ._PhysicalHeight = 0,
        ._ScalingFactor = scalingFactor,
        ._RefreshRate = 0.0f,
        ._Orientation = height > width ? MonitorOrientation::Portrait : MonitorOrientation::Landscape,
        ._IsPrimary = true
    });
}