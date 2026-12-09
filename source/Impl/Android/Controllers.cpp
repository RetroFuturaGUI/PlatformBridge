#include "Controllers.hpp"
#include "Android.hpp"
#include <android/input.h>
#include <android/keycodes.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <format>
#include <iterator>
#include <optional>

//Controllers arrive as the activity's key and motion events, which the Surface hands over. Their names, ids, player numbers
//and vibrators, and which ones are still connected, come from Java's InputDevice
namespace
{
    constexpr std::chrono::seconds ScanInterval { 1 }; //how often the system's devices are looked through for ones gone or new
    constexpr int32_t GamepadSources { AINPUT_SOURCE_GAMEPAD };

    /// @brief A connected controller's system device id, and the id Controllers gave it
    struct DeviceId
    {
        int32_t _DeviceId { 0 };
        uint32_t _Id { 0 };
    };

    std::vector<DeviceId> deviceIds {};
    std::chrono::steady_clock::time_point lastScan {};

    bool isGamepadSource(const int32_t sources)
    {
        return GamepadSources == (sources & GamepadSources) || AINPUT_SOURCE_JOYSTICK == (sources & AINPUT_SOURCE_JOYSTICK);
    }

    /// @brief Clears a Java exception a call left, and returns whether there was one
    bool clearException(JNIEnv* environment)
    {
        if(!environment->ExceptionCheck())
            return false;

        environment->ExceptionClear();
        return true;
    }

    /// @brief InputDevice.getDevice(deviceId), as a local reference, or nullptr
    jobject getInputDevice(JNIEnv* environment, const int32_t deviceId)
    {
        jclass deviceClass { environment->FindClass("android/view/InputDevice") };

        if(!deviceClass)
        {
            clearException(environment);
            return nullptr;
        }

        const jmethodID getDevice { environment->GetStaticMethodID(deviceClass, "getDevice", "(I)Landroid/view/InputDevice;") };
        jobject device { getDevice ? environment->CallStaticObjectMethod(deviceClass, getDevice, static_cast<jint>(deviceId)) : nullptr };
        environment->DeleteLocalRef(deviceClass);

        if(clearException(environment))
            return nullptr;

        return device;
    }

    /// @brief Calls an int getter of the InputDevice, 0 when it fails (an older system without it)
    int32_t callIntGetter(JNIEnv* environment, jobject device, const char* name)
    {
        jclass deviceClass { environment->GetObjectClass(device) };
        const jmethodID getter { environment->GetMethodID(deviceClass, name, "()I") };
        environment->DeleteLocalRef(deviceClass);

        if(!getter)
        {
            clearException(environment);
            return 0;
        }

        const jint value { environment->CallIntMethod(device, getter) };
        return clearException(environment) ? 0 : static_cast<int32_t>(value);
    }

    std::string getDeviceName(JNIEnv* environment, jobject device)
    {
        jclass deviceClass { environment->GetObjectClass(device) };
        const jmethodID getName { environment->GetMethodID(deviceClass, "getName", "()Ljava/lang/String;") };
        environment->DeleteLocalRef(deviceClass);

        if(!getName)
        {
            clearException(environment);
            return {};
        }

        jstring name { static_cast<jstring>(environment->CallObjectMethod(device, getName)) };

        if(clearException(environment) || !name)
            return {};

        const char* characters { environment->GetStringUTFChars(name, nullptr) };
        std::string result { characters ? characters : "" };

        if(characters)
            environment->ReleaseStringUTFChars(name, characters);

        environment->DeleteLocalRef(name);
        return result;
    }

    /// @brief The InputDevice's vibrator, as a local reference, or nullptr when it has none
    jobject getVibrator(JNIEnv* environment, const int32_t deviceId)
    {
        jobject device { getInputDevice(environment, deviceId) };

        if(!device)
            return nullptr;

        jclass deviceClass { environment->GetObjectClass(device) };
        const jmethodID getVibratorMethod { environment->GetMethodID(deviceClass, "getVibrator", "()Landroid/os/Vibrator;") };
        environment->DeleteLocalRef(deviceClass);
        jobject vibrator { getVibratorMethod ? environment->CallObjectMethod(device, getVibratorMethod) : nullptr };
        environment->DeleteLocalRef(device);

        if(clearException(environment) || !vibrator)
            return nullptr;

        jclass vibratorClass { environment->GetObjectClass(vibrator) };
        const jmethodID hasVibrator { environment->GetMethodID(vibratorClass, "hasVibrator", "()Z") };
        environment->DeleteLocalRef(vibratorClass);
        const bool isPresent { hasVibrator && JNI_TRUE == environment->CallBooleanMethod(vibrator, hasVibrator) };

        if(clearException(environment) || !isPresent)
        {
            environment->DeleteLocalRef(vibrator);
            return nullptr;
        }

        return vibrator;
    }

    /// @brief The controller behind the system device, as InputDevice tells it, or nothing when it is no controller
    std::optional<PlatformBridge::Controller> describeDevice(const int32_t deviceId)
    {
        JNIEnv* environment { PlatformBridge::Android::GetJniEnvironment() };

        if(!environment)
            return std::nullopt;

        jobject device { getInputDevice(environment, deviceId) };

        if(!device)
            return std::nullopt;

        if(!isGamepadSource(callIntGetter(environment, device, "getSources")))
        {
            environment->DeleteLocalRef(device);
            return std::nullopt;
        }

        PlatformBridge::Controller controller {};
        controller._Name = getDeviceName(environment, device);
        controller._VendorId = static_cast<uint16_t>(callIntGetter(environment, device, "getVendorId"));
        controller._ProductId = static_cast<uint16_t>(callIntGetter(environment, device, "getProductId"));
        controller._PlayerNumber = static_cast<uint32_t>(std::max(0, callIntGetter(environment, device, "getControllerNumber")));
        environment->DeleteLocalRef(device);

        if(controller._Name.empty())
            controller._Name = std::format("Controller {}", deviceId);

        if(jobject vibrator { getVibrator(environment, deviceId) })
        {
            controller._Features = PlatformBridge::ControllerFeatures::Rumble;
            environment->DeleteLocalRef(vibrator);
        }

        return controller;
    }

    /// @brief The system device ids connected now, through InputDevice.getDeviceIds()
    std::vector<int32_t> getDeviceIds()
    {
        JNIEnv* environment { PlatformBridge::Android::GetJniEnvironment() };

        if(!environment)
            return {};

        jclass deviceClass { environment->FindClass("android/view/InputDevice") };

        if(!deviceClass)
        {
            clearException(environment);
            return {};
        }

        const jmethodID getIds { environment->GetStaticMethodID(deviceClass, "getDeviceIds", "()[I") };
        jintArray ids { getIds ? static_cast<jintArray>(environment->CallStaticObjectMethod(deviceClass, getIds)) : nullptr };
        environment->DeleteLocalRef(deviceClass);

        if(clearException(environment) || !ids)
            return {};

        const jsize idCount { environment->GetArrayLength(ids) };
        std::vector<int32_t> result(static_cast<std::size_t>(idCount));
        environment->GetIntArrayRegion(ids, 0, idCount, reinterpret_cast<jint*>(result.data()));
        environment->DeleteLocalRef(ids);
        return result;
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

    /// @brief Takes a controller's key. Returns whether it is one of a controller's buttons
    bool readKey(PlatformBridge::Controller& controller, const int32_t key, const bool isDown)
    {
        using PlatformBridge::ControllerAxis;
        using PlatformBridge::ControllerButton;

        switch(key)
        {
            case AKEYCODE_BUTTON_A: setButton(controller, ControllerButton::South, isDown);
                return true;
            case AKEYCODE_BUTTON_B: setButton(controller, ControllerButton::East, isDown);
                return true;
            case AKEYCODE_BUTTON_X: setButton(controller, ControllerButton::West, isDown);
                return true;
            case AKEYCODE_BUTTON_Y: setButton(controller, ControllerButton::North, isDown);
                return true;
            case AKEYCODE_BUTTON_L1: setButton(controller, ControllerButton::LeftShoulder, isDown);
                return true;
            case AKEYCODE_BUTTON_R1: setButton(controller, ControllerButton::RightShoulder, isDown);
                return true;
            case AKEYCODE_BUTTON_THUMBL: setButton(controller, ControllerButton::LeftStick, isDown);
                return true;
            case AKEYCODE_BUTTON_THUMBR: setButton(controller, ControllerButton::RightStick, isDown);
                return true;
            case AKEYCODE_BUTTON_SELECT: setButton(controller, ControllerButton::Back, isDown);
                return true;
            case AKEYCODE_BUTTON_START: setButton(controller, ControllerButton::Start, isDown);
                return true;
            case AKEYCODE_BUTTON_MODE: setButton(controller, ControllerButton::Guide, isDown);
                return true;
            case AKEYCODE_DPAD_UP: setButton(controller, ControllerButton::DirectionalPadUp, isDown);
                return true;
            case AKEYCODE_DPAD_DOWN: setButton(controller, ControllerButton::DirectionalPadDown, isDown);
                return true;
            case AKEYCODE_DPAD_LEFT: setButton(controller, ControllerButton::DirectionalPadLeft, isDown);
                return true;
            case AKEYCODE_DPAD_RIGHT: setButton(controller, ControllerButton::DirectionalPadRight, isDown);
                return true;
            case AKEYCODE_BUTTON_L2: setAxis(controller, ControllerAxis::LeftTrigger, isDown ? 1.0f : 0.0f);
                return true;
            case AKEYCODE_BUTTON_R2: setAxis(controller, ControllerAxis::RightTrigger, isDown ? 1.0f : 0.0f);
                return true;
            default:
                return false;
        }
    }

    void readMotion(PlatformBridge::Controller& controller, const AInputEvent* event)
    {
        using PlatformBridge::ControllerAxis;
        using PlatformBridge::ControllerButton;

        const auto axis = [event](const int32_t code) { return AMotionEvent_getAxisValue(event, code, 0); };

        //Android counts the sticks' Y down, and gives the right stick as Z and RZ!
        setAxis(controller, ControllerAxis::LeftStickX, axis(AMOTION_EVENT_AXIS_X));
        setAxis(controller, ControllerAxis::LeftStickY, -axis(AMOTION_EVENT_AXIS_Y));
        setAxis(controller, ControllerAxis::RightStickX, axis(AMOTION_EVENT_AXIS_Z));
        setAxis(controller, ControllerAxis::RightStickY, -axis(AMOTION_EVENT_AXIS_RZ));
        setAxis(controller, ControllerAxis::LeftTrigger, std::max(axis(AMOTION_EVENT_AXIS_LTRIGGER), axis(AMOTION_EVENT_AXIS_BRAKE)));
        setAxis(controller, ControllerAxis::RightTrigger, std::max(axis(AMOTION_EVENT_AXIS_RTRIGGER), axis(AMOTION_EVENT_AXIS_GAS)));

        //A pad whose directional pad is a hat sends it as axes, not keys!
        const float
            hatX { axis(AMOTION_EVENT_AXIS_HAT_X) },
            hatY { axis(AMOTION_EVENT_AXIS_HAT_Y) };
        setButton(controller, ControllerButton::DirectionalPadLeft, -0.5f > hatX);
        setButton(controller, ControllerButton::DirectionalPadRight, 0.5f < hatX);
        setButton(controller, ControllerButton::DirectionalPadUp, -0.5f > hatY);
        setButton(controller, ControllerButton::DirectionalPadDown, 0.5f < hatY);
    }
}

void PlatformBridge::Controllers::NewFrame()
{
    for(Controller& controller : _controllers)
        controller._PreviousButtons = controller._Buttons;

    const std::chrono::steady_clock::time_point now { std::chrono::steady_clock::now() };

    if(now - lastScan < ScanInterval)
        return;

    lastScan = now;
    const std::vector<int32_t> presentIds { getDeviceIds() };

    //Gone ones first, then the ones connected since, which may not have sent an event yet
    std::erase_if(deviceIds, [&presentIds](const DeviceId& device)
    {
        if(std::ranges::contains(presentIds, device._DeviceId))
            return false;

        removeController(device._Id);
        return true;
    });

    for(const int32_t deviceId : presentIds)
    {
        if(std::ranges::contains(deviceIds, deviceId, &DeviceId::_DeviceId))
            continue;

        std::optional<Controller> controller { describeDevice(deviceId) };

        if(!controller)
            continue;

        deviceIds.push_back(DeviceId { ._DeviceId = deviceId, ._Id = addController(std::move(*controller))._Id });
    }
}

void PlatformBridge::Controllers::Stop()
{
    for(const Controller& controller : _controllers)
        SetRumble(controller._Id, {});

    deviceIds.clear();
    _controllers.clear();
}

bool PlatformBridge::Controllers::PushEvent(const AInputEvent* event)
{
    if(!event)
        return false;

    if(!isGamepadSource(AInputEvent_getSource(event)))
        return false;

    const int32_t deviceId { AInputEvent_getDeviceId(event) };
    auto found { std::ranges::find(deviceIds, deviceId, &DeviceId::_DeviceId) };

    //Connected since the last scan
    if(deviceIds.end() == found)
    {
        std::optional<Controller> controller { describeDevice(deviceId) };

        if(!controller)
            return false;

        deviceIds.push_back(DeviceId { ._DeviceId = deviceId, ._Id = addController(std::move(*controller))._Id });
        found = std::prev(deviceIds.end());
    }

    Controller* controller { findController(found->_Id) };

    if(!controller)
        return false;

    if(AINPUT_EVENT_TYPE_KEY == AInputEvent_getType(event))
        return readKey(*controller, AKeyEvent_getKeyCode(event), AKEY_EVENT_ACTION_UP != AKeyEvent_getAction(event));

    if(AINPUT_EVENT_TYPE_MOTION != AInputEvent_getType(event))
        return false;

    readMotion(*controller, event);
    return true;
}

bool PlatformBridge::Controllers::SetRumble(const uint32_t id, const ControllerRumble& rumble)
{
    Controller* controller { findController(id) };

    if(!controller)
        return false;

    if(ControllerFeatures::None == (controller->_Features & ControllerFeatures::Rumble))
        return false;

    const auto found { std::ranges::find(deviceIds, id, &DeviceId::_Id) };

    if(deviceIds.end() == found)
        return false;

    JNIEnv* environment { Android::GetJniEnvironment() };

    if(!environment)
        return false;

    jobject vibrator { getVibrator(environment, found->_DeviceId) };

    if(!vibrator)
        return false;

    //A controller's vibrator has one strength, so the stronger motor's is taken. It repeats a one-second step until cancelled, so it runs until set again
    const float strength { std::clamp(std::max(rumble._LowFrequency, rumble._HighFrequency), 0.0f, 1.0f) };
    jclass vibratorClass { environment->GetObjectClass(vibrator) };
    bool isSet { false };

    if(0.0f == strength)
    {
        const jmethodID cancel { environment->GetMethodID(vibratorClass, "cancel", "()V") };

        if(cancel)
            environment->CallVoidMethod(vibrator, cancel);

        isSet = nullptr != cancel && !clearException(environment);
    }
    else
    {
        jclass effectClass { environment->FindClass("android/os/VibrationEffect") };
        const jmethodID
            createWaveform { effectClass ? environment->GetStaticMethodID(effectClass, "createWaveform", "([J[II)Landroid/os/VibrationEffect;") : nullptr },
            vibrate { environment->GetMethodID(vibratorClass, "vibrate", "(Landroid/os/VibrationEffect;)V") };

        if(createWaveform && vibrate)
        {
            const jlong timing { 1000 };
            const jint amplitude { static_cast<jint>(std::lround(1.0f + strength * 254.0f)) };
            jlongArray timings { environment->NewLongArray(1) };
            jintArray amplitudes { environment->NewIntArray(1) };
            environment->SetLongArrayRegion(timings, 0, 1, &timing);
            environment->SetIntArrayRegion(amplitudes, 0, 1, &amplitude);
            jobject effect { environment->CallStaticObjectMethod(effectClass, createWaveform, timings, amplitudes, static_cast<jint>(0)) };

            if(!clearException(environment) && effect)
            {
                environment->CallVoidMethod(vibrator, vibrate, effect);
                isSet = !clearException(environment);
            }

            if(effect)
                environment->DeleteLocalRef(effect);

            environment->DeleteLocalRef(timings);
            environment->DeleteLocalRef(amplitudes);
        }

        clearException(environment); //an older system without VibrationEffect

        if(effectClass)
            environment->DeleteLocalRef(effectClass);
    }

    environment->DeleteLocalRef(vibratorClass);
    environment->DeleteLocalRef(vibrator);

    if(!isSet)
        return false;

    controller->_Rumble = rumble;
    return true;
}