// The console has neither a keyboard nor a mouse. Its controllers are read in Controllers.cpp
#include "Input.hpp"
#include "Controllers.hpp"

PlatformBridge::Input::~Input()
{
}

void PlatformBridge::Input::Refresh()
{
}

void PlatformBridge::Input::Stop()
{
    Controllers::Stop();
}

void PlatformBridge::Input::NewFrame()
{
    Controllers::NewFrame();
}

const std::string& PlatformBridge::Input::GetInputString()
{
    return _inputStringBuffer;
}

PlatformBridge::WheelDelta PlatformBridge::Input::GetWheelDelta()
{
    return _wheelDelta;
}

float PlatformBridge::Input::GetPinchScale()
{
    return _pinchScale;
}

uint32_t PlatformBridge::Input::GetWheelScrollLines()
{
    return 3;
}

uint32_t PlatformBridge::Input::GetKeyStrokeCount(const uint32_t)
{
    return 0;
}

void PlatformBridge::Input::SetActiveWindow(const uint64_t window)
{
    _activeWindow = window;
}

void PlatformBridge::Input::SetActiveDisplay(void* display)
{
    _display = display;
}

PlatformBridge::KeyPressState PlatformBridge::Input::GetKeyPressState(const uint32_t)
{
    return KeyPressState::Release;
}

bool PlatformBridge::Input::IsKeyDown(const uint32_t)
{
    return false;
}

bool PlatformBridge::Input::IsKeyPhysicallyDown(const uint32_t)
{
    return false;
}

uint32_t PlatformBridge::Input::GetLastKeySym()
{
    return 0;
}

uint32_t PlatformBridge::Input::GetKeyPressCount(const uint32_t)
{
    return 0;
}

PlatformBridge::KeyboardUseState PlatformBridge::Input::GetKeyboardUseState()
{
    return KeyboardUseState::KeyReleased;
}

void* PlatformBridge::Input::GetActiveDisplay()
{
    return _display;
}

uint64_t PlatformBridge::Input::GetActiveWindowID()
{
    return _activeWindow;
}

bool PlatformBridge::Input::IsMouseButtonDown(const MouseButton)
{
    return false;
}

PlatformBridge::MousePressState PlatformBridge::Input::GetMousePressState(const MouseButton)
{
    return MousePressState::Release;
}

bool PlatformBridge::Input::GetMouseWindowPosition(int32_t&, int32_t&)
{
    return false;
}

std::chrono::milliseconds PlatformBridge::Input::GetDoubleClickTime()
{
    return std::chrono::milliseconds { 400 };
}