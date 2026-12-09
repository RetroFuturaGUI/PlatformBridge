#include "Input.hpp"
#include "Controllers.hpp"
#include "LinuxHeaders.hpp"
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <X11/extensions/XInput2.h>
#include <print>
#include <chrono>
#include <cmath>
#include <thread>
#include <format>
#include <string_view>
#include <utility>

//Input reads X11 through a connection. Its thread reads that connection's events while GLFW reads its own on the GUI thread: sharing one, each would take events the other waits for, and a selection made
//through it would replace the one GLFW made on its window
namespace
{
    int32_t xInputOpcode { -1 }; //XInput2's extension opcode on Input's connection, -1 without XInput2
    Display* ownDisplay { nullptr };
    XErrorHandler previousErrorHandler { nullptr };

    //Errors on Input's own connection are ignored. Selecting on a window destroyed meanwhile (a dialog closed) raises
    //BadWindow, which Xlib's default handler would end the program for. Every other connection's go on as before
    int32_t ignoreOwnErrors(Display* display, XErrorEvent* error)
    {
        if(display == ownDisplay)
            return 0;

        if(!previousErrorHandler)
            return 0;

        return previousErrorHandler(display, error);
    }

    //The wheel's notches arrive as presses of buttons 4 to 7. Only one client may select button events on a window, and
    //GLFW does on its windows, so they're read as XInput2 raw events from the root window instead, which any number of
    //clients may select. They come wherever the pointer is. The GUI takes the wheel only while it's over one of its windows
    void selectRawWheel(Display* display)
    {
        if(!display)
            return;

        int32_t
            event { 0 },
            error { 0 },
            major { 2 },
            minor { 0 };

        if(!XQueryExtension(display, "XInputExtension", &xInputOpcode, &event, &error))
        {
            xInputOpcode = -1;
            return;
        }

        if(Success != XIQueryVersion(display, &major, &minor))
        {
            xInputOpcode = -1;
            return;
        }

        unsigned char bits[XIMaskLen(XI_LASTEVENT)] {};
        XISetMask(bits, XI_RawButtonPress);

        XIEventMask mask {};
        mask.deviceid = XIAllMasterDevices;
        mask.mask_len = sizeof(bits);
        mask.mask = bits;

        XISelectEvents(display, DefaultRootWindow(display), &mask, 1);
        XFlush(display);
    }
}

//Opens Input's own connection, once. Call with _inputMutex locked
static void openOwnDisplay(void*& display, bool& ownsDisplay, uint64_t& rootWindow)
{
    if(display)
        return;

    Display* opened { XOpenDisplay(nullptr) };

    if(!opened)
        return;

    ownDisplay = opened;

    if(!previousErrorHandler)
        previousErrorHandler = XSetErrorHandler(&ignoreOwnErrors);

    selectRawWheel(opened);
    display = opened;
    ownsDisplay = true;
    rootWindow = DefaultRootWindow(opened);
}

void PlatformBridge::Input::Refresh()
{
    {
        std::scoped_lock lock(_inputMutex);
        _inputStringBuffer.reserve(64);
        openOwnDisplay(_display, _ownsDisplay, _rootWindow);
        _rawDisplay = _display;
        _currentWindow = 0;
        _rawWindow = 0;
    }

    if (!_display)
    {
        std::println("Cannot open display");
        return;
    }

    initThread();
}

void PlatformBridge::Input::Stop()
{
    Controllers::Stop();
    _running = false;

    if(_keyboardInputThread.joinable())
        _keyboardInputThread.join();

    std::scoped_lock lock(_inputMutex);

    if (_display && _currentWindow != 0)
        XSelectInput(static_cast<Display*>(_display), static_cast<Window>(_currentWindow), NoEventMask);

    _currentWindow = 0;
    _rawWindow = 0;
    _heldKeys.clear();
    _keyPressCounts.clear();
    _inputStringBuffer.clear();
    _pendingInputString.clear();
    _keyStrokeCounts.clear();
    _pendingKeyStrokeCounts.clear();
    _wheelDelta = WheelDelta {};
    _pendingWheelDelta = WheelDelta {};
    _pinchScale = 1.0f;
    _pendingPinchScale = 1.0f;
}

void PlatformBridge::Input::NewFrame()
{
    Controllers::NewFrame();

    //The key thread keeps writing the pending values; the frame's values are the GUI thread's alone, so GetInputString can hand out its buffer
    std::scoped_lock lock(_inputMutex);
    _inputStringBuffer.swap(_pendingInputString);
    _pendingInputString.clear();
    _keyStrokeCounts.swap(_pendingKeyStrokeCounts);
    _pendingKeyStrokeCounts.clear();
    _wheelDelta = std::exchange(_pendingWheelDelta, WheelDelta {});
    _pinchScale = std::exchange(_pendingPinchScale, 1.0f);
}

void PlatformBridge::Input::initThread()
{
    if(_keyboardInputThread.get_id() != std::thread::id())
        return;

    _running = true;
    _keyboardInputThread = std::thread(captureKeyStroke);
}

PlatformBridge::Input::~Input()
{
    Stop();

    if (_display && _ownsDisplay)
        XCloseDisplay(static_cast<Display*>(_display));

    ownDisplay = nullptr;
    _display = nullptr;
    _rawDisplay = nullptr;
    _ownsDisplay = false;
}

//Every few milliseconds: the pointer's position, buttons and modifiers, then whatever events wait on Input's connection.
//Only this connection's events are read, so the pending ones are all there is and XNextEvent never waits. All of it runs
//with _inputMutex locked, as the GUI thread's calls use the same connection
void PlatformBridge::Input::captureKeyStroke()
{
    XEvent event {};
    char buffer[64];

    while (_running)
    {
        {
            std::scoped_lock lock(_inputMutex);
            Display* display { static_cast<Display*>(_display) };

            if(display && 0 != _rootWindow)
            {
                Window rootReturn, childReturn;
                int32_t rootX, rootY, windowX, windowY;
                uint32_t pointerMask { 0 };

                if (XQueryPointer(display, static_cast<Window>(_rootWindow), &rootReturn, &childReturn, &rootX, &rootY, &windowX, &windowY, &pointerMask))
                {
                    _mouseScreenX = rootX;
                    _mouseScreenY = rootY;
                    _mouseButtonStateMask = 0;

                    if (pointerMask & Button1Mask)
                        _mouseButtonStateMask |= static_cast<uint32_t>(MouseButton::Left);

                    if (pointerMask & Button2Mask)
                        _mouseButtonStateMask |= static_cast<uint32_t>(MouseButton::Middle);

                    if (pointerMask & Button3Mask)
                        _mouseButtonStateMask |= static_cast<uint32_t>(MouseButton::Right);
                }

                while(0 < XPending(display))
                {
                    XNextEvent(display, &event);

                    switch(event.type)
                    {
                        case KeyPress:
                        {
                            KeySym keysym;
                            const int32_t length { XLookupString(&event.xkey, buffer, sizeof(buffer), &keysym, nullptr) }; //0 for keys without text; \b and \r for Backspace and Enter
                            _pendingInputString.append(buffer, length); //buffer isn't null-terminated
                            std::println("Key pressed: {} (keysym=0x{:X})", std::string_view(buffer, length), static_cast<unsigned long>(keysym));

                            //Only a genuine released->pressed edge counts as a new press! X11 auto-repeat re-fires
                            //KeyPress for a key that's already held, and _heldKeys distinguishes the two
                            if (!_heldKeys.contains(static_cast<uint32_t>(keysym)))
                                ++_keyPressCounts[static_cast<uint32_t>(keysym)];

                            ++_pendingKeyStrokeCounts[static_cast<uint32_t>(keysym)]; //repeats included
                            _heldKeys.insert(static_cast<uint32_t>(keysym));
                            _keyboardUseState = _lastKeySym == keysym ? KeyboardUseState::SameKeyPressed : KeyboardUseState::KeyPressed;
                            _lastKeySym = keysym;
                        } break;
                        case KeyRelease:
                        {
                            //XLookupString isn't valid here (no key text on release). XLookupKeysym gives us just enough
                            //to know which key this release belongs to, so it can be removed from _heldKeys
                            const KeySym releasedKeysym = XLookupKeysym(&event.xkey, 0);
                            _heldKeys.erase(static_cast<uint32_t>(releasedKeysym));

                            // releasing another key, like Shift, leaves the last one pressed alone, which may still be held and repeating
                            if (_lastKeySym == releasedKeysym)
                                _lastKeySym = 0;

                            if (_heldKeys.empty())
                                _keyboardUseState = KeyboardUseState::KeyReleased;

                            std::println("Key released");
                        } break;
                        case GenericEvent:
                        {
                            if(xInputOpcode != event.xcookie.extension)
                                break;

                            if(!XGetEventData(display, &event.xcookie))
                                break;

                            if(XI_RawButtonPress == event.xcookie.evtype)
                                readWheelButton(static_cast<const XIRawEvent*>(event.xcookie.data)->detail, pointerMask);

                            XFreeEventData(display, &event.xcookie);
                        } break;
                        default:
                            break;
                    }
                }
            }
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
}

//The wheel comes as buttons: 4 and 5 turn it up and down, 6 and 7 tilt it left and right, one notch per press. Call with _inputMutex locked
void PlatformBridge::Input::readWheelButton(const int32_t button, const uint32_t modifiers)
{
    switch (button)
    {
        case 4:
        case 5:
        {
            const float notches { 4 == button ? 1.0f : -1.0f };

            //Ctrl makes it a pinch and Shift turns it sideways, as on Windows
            if (0 != (modifiers & ControlMask))
                _pendingPinchScale *= std::pow(_pinchScalePerNotch, notches);
            else if (0 != (modifiers & ShiftMask))
                _pendingWheelDelta._X -= notches;
            else
                _pendingWheelDelta._Y += notches;
        } break;
        case 6:
            _pendingWheelDelta._X -= 1.0f;
            break;
        case 7:
            _pendingWheelDelta._X += 1.0f;
            break;
        default:
            break;
    }
}

PlatformBridge::KeyboardUseState PlatformBridge::Input::GetKeyboardUseState()
{
    return _keyboardUseState;
}

const std::string& PlatformBridge::Input::GetInputString()
{
    return _inputStringBuffer; //only NewFrame writes it, on the same thread as the readers
}

PlatformBridge::WheelDelta PlatformBridge::Input::GetWheelDelta()
{
    std::scoped_lock lock(_inputMutex);
    return _wheelDelta;
}

float PlatformBridge::Input::GetPinchScale()
{
    std::scoped_lock lock(_inputMutex);
    return _pinchScale;
}

uint32_t PlatformBridge::Input::GetWheelScrollLines()
{
    return 3; //X11 has no system setting, so desktops default it is
}

uint32_t PlatformBridge::Input::GetKeyStrokeCount(const uint32_t key)
{
    std::scoped_lock lock(_inputMutex);
    const auto it = _keyStrokeCounts.find(key);
    return it != _keyStrokeCounts.end() ? it->second : 0;
}

//Key events of the window the keyboard goes to, selected through Input's own connection. Any number of clients may
//select key events on a window, so GLFW's selection on it stays as it was
void PlatformBridge::Input::SetActiveWindow(const uint64_t window, const uint64_t rawWindow)
{
    std::scoped_lock lock(_inputMutex);

    if (!_display)
    {
        _currentWindow = 0;
        _rawWindow = 0;
        return;
    }

    Display* display { static_cast<Display*>(_display) };

    if (_currentWindow == window && _rawWindow == rawWindow)
        return;

    if (0 != _currentWindow)
        XSelectInput(display, static_cast<Window>(_currentWindow), NoEventMask); //a window destroyed meanwhile raises BadWindow, which ignoreOwnErrors drops

    _currentWindow = window;
    _rawWindow = rawWindow;

    if (0 != window)
        XSelectInput(display, static_cast<Window>(window), KeyPressMask | KeyReleaseMask);

    XFlush(display);
}

//The connection GLFW's windows live on. Input keeps its own instead (see the top of the file), so a display only makes
//sure that one is open and read, and none stops the key events
void PlatformBridge::Input::SetActiveDisplay(void* display)
{
    if (!display)
    {
        SetActiveWindow(0);
        return;
    }

    {
        std::scoped_lock lock(_inputMutex);
        openOwnDisplay(_display, _ownsDisplay, _rootWindow);
        _rawDisplay = _display;
    }

    if (!_display)
        return;

    initThread();
}

void* PlatformBridge::Input::GetActiveDisplay()
{
    return _display;
}

uint64_t PlatformBridge::Input::GetActiveWindowID()
{
    return _currentWindow;
}

PlatformBridge::KeyPressState PlatformBridge::Input::GetKeyPressState(const uint32_t key)
{
    if(_lastKeySym == key && _keyboardUseState == KeyboardUseState::SameKeyPressed)
        return KeyPressState::Repeat;

    if(_lastKeySym == key)
        return KeyPressState::Press;

    return KeyPressState::Release;
}

uint32_t PlatformBridge::Input::GetLastKeySym()
{
    std::scoped_lock lock(_inputMutex);
    return _lastKeySym;
}

uint32_t PlatformBridge::Input::GetKeyPressCount(const uint32_t key)
{
    std::scoped_lock lock(_inputMutex);
    const auto it = _keyPressCounts.find(key);
    return it != _keyPressCounts.end() ? it->second : 0;
}

bool PlatformBridge::Input::IsKeyDown(const uint32_t key)
{
    std::scoped_lock lock(_inputMutex);
    return _heldKeys.contains(key);
}

bool PlatformBridge::Input::IsKeyPhysicallyDown(const uint32_t key)
{
    std::scoped_lock lock(_inputMutex);

    if (!_display)
        return false;

    Display* display { static_cast<Display*>(_display) };
    const KeyCode code { XKeysymToKeycode(display, static_cast<KeySym>(key)) };

    if (0 == code)
        return false;

    //One bit per key code, as the server sees the keyboard now
    char keys[32] {};
    XQueryKeymap(display, keys);
    return 0 != (keys[code / 8] & (1 << (code % 8)));
}

bool PlatformBridge::Input::IsMouseButtonDown(const MouseButton button)
{
    std::scoped_lock lock(_inputMutex);
    return (_mouseButtonStateMask & static_cast<uint32_t>(button)) != 0;
}

PlatformBridge::MousePressState PlatformBridge::Input::GetMousePressState(const MouseButton button)
{
    std::scoped_lock lock(_inputMutex);

    const uint32_t mask = static_cast<uint32_t>(button);
    const bool isDown = (_mouseButtonStateMask & mask) != 0;
    const bool wasDown = (static_cast<uint32_t>(_previousMouseButtons) & mask) != 0;

    _previousMouseButtons = isDown
        ? static_cast<MouseButton>(static_cast<uint32_t>(_previousMouseButtons) | mask)
        : static_cast<MouseButton>(static_cast<uint32_t>(_previousMouseButtons) & ~mask);

    if (!isDown)
        return MousePressState::Release;

    return wasDown ? MousePressState::Repeat : MousePressState::Press;
}

bool PlatformBridge::Input::GetMouseWindowPosition(const uint64_t window, int32_t& x, int32_t& y)
{
    std::scoped_lock lock(_inputMutex);

    if (!_display || window == 0)
        return false;

    Display* display = static_cast<Display*>(_display);
    Window childReturn;
    int32_t relativeX = 0, relativeY { 0 };

    if (!XTranslateCoordinates(display, DefaultRootWindow(display), static_cast<Window>(window),
        _mouseScreenX, _mouseScreenY, &relativeX, &relativeY, &childReturn))
        return false;

    x = relativeX;
    y = relativeY;
    return true;
}

bool PlatformBridge::Input::IsWindowUnderMouse(const uint64_t window)
{
    std::scoped_lock lock(_inputMutex);

    if (!_display || 0 == window)
        return false;

    Display* display = static_cast<Display*>(_display);

    //From the root down through the windows under the pointer, a window manager's frame included. The window is the one under the mouse when it lies on that path
    Window current = DefaultRootWindow(display);

    while (0 != current)
    {
        if (static_cast<Window>(window) == current)
            return true;

        Window
            rootReturn { 0 },
            childReturn { 0 };
        int32_t
            rootX { 0 },
            rootY { 0 },
            windowX { 0 },
            windowY { 0 };
        uint32_t mask { 0 };

        if (!XQueryPointer(display, current, &rootReturn, &childReturn, &rootX, &rootY, &windowX, &windowY, &mask))
            return false;

        current = childReturn;
    }

    return false;
}

std::chrono::milliseconds PlatformBridge::Input::GetDoubleClickTime()
{
    return std::chrono::milliseconds(400); //X11 has no system setting; desktops default to about this
}