#include "Input.hpp"
#include "Controllers.hpp"
#include "Definitions.hpp"
#include "Monitors.hpp"
#include <algorithm>
#include <utility>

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
    std::scoped_lock lock(_inputMutex);
    _inputStringBuffer.swap(_pendingInputString);
    _pendingInputString.clear();
    _keyStrokeCounts.swap(_pendingKeyStrokeCounts);
    _pendingKeyStrokeCounts.clear();
    _wheelDelta = std::exchange(_pendingWheelDelta, WheelDelta {});
    _pinchScale = std::exchange(_pendingPinchScale, 1.0f);
    followTouches(std::chrono::steady_clock::now());
}

void PlatformBridge::Input::followTouches(const std::chrono::steady_clock::time_point now)
{
    //How far a finger may wander and still tap or hold. 8 of Android's density-independent pixels
    const MonitorInfo* screen { Monitors::GetPrimaryMonitor() };
    const float slop { 8.0f * (screen ? screen->_ScalingFactor : 1.0f) };
    constexpr std::chrono::milliseconds holdTime { 300 };

    //One press or release per frame, so a tap's press shows in one frame and its release in the next, however quickly the
    //finger left again. The moves before the next press or release go at once
    std::size_t taken { 0 };
    bool hasChangedButton { false };

    for(; taken < _pendingTouches.size(); ++taken)
    {
        const TouchEvent& touch { _pendingTouches[taken] };

        if(hasChangedButton && TouchEvent::Kind::Move != touch._Kind)
            break;

        if(TouchEvent::Kind::Down == touch._Kind)
        {
            //Not a press yet. It may still turn into a drag that scrolls
            _touchPhase = TouchPhase::Deciding;
            _touchDownAt = now;
            _touchDownX = touch._X;
            _touchDownY = touch._Y;
            _touchX = touch._X;
            _touchY = touch._Y;
            _hasTouched = true;
            continue;
        }

        if(TouchEvent::Kind::Move == touch._Kind)
        {
            const float
                fromDownX { static_cast<float>(touch._X - _touchDownX) },
                fromDownY { static_cast<float>(touch._Y - _touchDownY) };

            //Past the slop, an undecided touch scrolls from where it went down
            if(TouchPhase::Deciding == _touchPhase && slop * slop < fromDownX * fromDownX + fromDownY * fromDownY)
                _touchPhase = TouchPhase::Scrolling;

            if(TouchPhase::Scrolling == _touchPhase)
            {
                _wheelDelta._DragX += static_cast<float>(touch._X - _touchX);
                _wheelDelta._DragY += static_cast<float>(touch._Y - _touchY);
            }

            //Undecided, the cursor stays where the finger went down, which a tap then presses
            if(TouchPhase::Deciding != _touchPhase)
            {
                _touchX = touch._X;
                _touchY = touch._Y;
            }

            continue;
        }

        //Up. A tap presses now and lets go in the next frame. The release stays queued until then
        if(TouchPhase::Deciding == _touchPhase)
        {
            _mouseButtonStateMask |= static_cast<uint32_t>(MouseButton::Left);
            _touchPhase = TouchPhase::Pressing;
            hasChangedButton = true;
            break;
        }

        if(TouchPhase::Pressing == _touchPhase)
        {
            _mouseButtonStateMask &= ~static_cast<uint32_t>(MouseButton::Left);
            hasChangedButton = true;
        }

        //A scroll ends without a click
        _touchPhase = TouchPhase::None;
        _touchX = touch._X;
        _touchY = touch._Y;
    }

    _pendingTouches.erase(_pendingTouches.begin(), _pendingTouches.begin() + static_cast<std::ptrdiff_t>(taken));

    //A finger held still long enough presses, for a slider to drag or a text to select
    if(TouchPhase::Deciding == _touchPhase && !hasChangedButton && holdTime <= now - _touchDownAt)
    {
        _mouseButtonStateMask |= static_cast<uint32_t>(MouseButton::Left);
        _touchPhase = TouchPhase::Pressing;
    }
}

void PlatformBridge::Input::PushTouch(const bool isDown, const int32_t x, const int32_t y)
{
    std::scoped_lock lock(_inputMutex);
    _pendingTouches.push_back(TouchEvent { ._Kind = isDown ? TouchEvent::Kind::Down : TouchEvent::Kind::Up, ._X = x, ._Y = y });
}

void PlatformBridge::Input::PushTouchMove(const int32_t x, const int32_t y)
{
    std::scoped_lock lock(_inputMutex);

    //Moves between two presses or releases only matter where they end
    if(!_pendingTouches.empty() && TouchEvent::Kind::Move == _pendingTouches.back()._Kind)
    {
        _pendingTouches.back()._X = x;
        _pendingTouches.back()._Y = y;
        return;
    }

    _pendingTouches.push_back(TouchEvent { ._Kind = TouchEvent::Kind::Move, ._X = x, ._Y = y });
}

void PlatformBridge::Input::PushKey(const uint32_t key, const bool isDown, std::string_view text)
{
    std::scoped_lock lock(_inputMutex);

    if(!isDown)
    {
        _heldKeys.erase(key);

        if(_lastKeySym == key)
            _keyboardUseState = KeyboardUseState::KeyReleased;

        return;
    }

    const bool isRepeat { _heldKeys.contains(key) };

    if(!isRepeat)
    {
        _heldKeys.insert(key);
        ++_keyPressCounts[key];
    }

    ++_pendingKeyStrokeCounts[key];
    _keyboardUseState = isRepeat && _lastKeySym == key ? KeyboardUseState::SameKeyPressed : KeyboardUseState::KeyPressed;
    _lastKeySym = key;

    //Backspace and Enter go into the typed text as \b and \r, as on the desktop
    if(PB_KEY_BACKSPACE == key)
        _pendingInputString += '\b';
    else if(PB_KEY_RETURN == key || PB_KEY_KP_ENTER == key)
        _pendingInputString += '\r';
    else
        _pendingInputString += text;
}

PlatformBridge::KeyboardUseState PlatformBridge::Input::GetKeyboardUseState()
{
    return _keyboardUseState;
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

uint32_t PlatformBridge::Input::GetKeyStrokeCount(const uint32_t key)
{
    const auto found { _keyStrokeCounts.find(key) };
    return _keyStrokeCounts.end() == found ? 0 : found->second;
}

void PlatformBridge::Input::SetActiveWindow(const uint64_t window)
{
    std::scoped_lock lock(_inputMutex);
    _activeWindow = window;
}

void PlatformBridge::Input::SetActiveDisplay(void* display)
{
    _display = display;
}

void* PlatformBridge::Input::GetActiveDisplay()
{
    return _display;
}

uint64_t PlatformBridge::Input::GetActiveWindowID()
{
    std::scoped_lock lock(_inputMutex);
    return _activeWindow;
}

PlatformBridge::KeyPressState PlatformBridge::Input::GetKeyPressState(const uint32_t key)
{
    if(_lastKeySym == key && _keyboardUseState == KeyboardUseState::SameKeyPressed)
        return KeyPressState::Repeat;

    if(_lastKeySym == key && _keyboardUseState != KeyboardUseState::KeyReleased)
        return KeyPressState::Press;

    return KeyPressState::Release;
}

uint32_t PlatformBridge::Input::GetLastKeySym()
{
    return _lastKeySym;
}

uint32_t PlatformBridge::Input::GetKeyPressCount(const uint32_t key)
{
    std::scoped_lock lock(_inputMutex);
    const auto found { _keyPressCounts.find(key) };
    return _keyPressCounts.end() == found ? 0 : found->second;
}

bool PlatformBridge::Input::IsKeyDown(const uint32_t key)
{
    std::scoped_lock lock(_inputMutex);
    return _heldKeys.contains(key);
}

bool PlatformBridge::Input::IsKeyPhysicallyDown(const uint32_t key)
{
    return IsKeyDown(key); //every key the app can know of reaches it
}

bool PlatformBridge::Input::IsMouseButtonDown(const MouseButton button)
{
    std::scoped_lock lock(_inputMutex);
    return 0 != (_mouseButtonStateMask & static_cast<uint32_t>(button));
}

PlatformBridge::MousePressState PlatformBridge::Input::GetMousePressState(const MouseButton button)
{
    std::scoped_lock lock(_inputMutex);

    const uint32_t mask { static_cast<uint32_t>(button) };
    const bool
        isDown { 0 != (_mouseButtonStateMask & mask) },
        wasDown { 0 != (static_cast<uint32_t>(_previousMouseButtons) & mask) };

    _previousMouseButtons = isDown
        ? static_cast<MouseButton>(static_cast<uint32_t>(_previousMouseButtons) | mask)
        : static_cast<MouseButton>(static_cast<uint32_t>(_previousMouseButtons) & ~mask);

    if(!isDown)
        return MousePressState::Release;

    return wasDown ? MousePressState::Repeat : MousePressState::Press;
}

bool PlatformBridge::Input::GetMouseWindowPosition(int32_t& x, int32_t& y)
{
    std::scoped_lock lock(_inputMutex);

    if(!_hasTouched)
        return false;

    x = _touchX;
    y = _touchY;
    return true;
}

std::chrono::milliseconds PlatformBridge::Input::GetDoubleClickTime()
{
    return std::chrono::milliseconds { 400 };
}