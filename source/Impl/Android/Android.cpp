#include "Android.hpp"
#include <android/native_activity.h>

namespace
{
    ANativeActivity* currentActivity { nullptr };
}

void PlatformBridge::Android::SetActivity(ANativeActivity* activity)
{
    currentActivity = activity;
}

ANativeActivity* PlatformBridge::Android::GetActivity()
{
    return currentActivity;
}

void PlatformBridge::Android::UseMediaVolume()
{
    if(!currentActivity)
        return;

    JNIEnv* environment { GetJniEnvironment() };

    if(!environment)
        return;

    //Activity.setVolumeControlStream(AudioManager.STREAM_MUSIC), which is 3
    jclass activityClass { environment->GetObjectClass(currentActivity->clazz) };
    const jmethodID setVolumeControlStream { environment->GetMethodID(activityClass, "setVolumeControlStream", "(I)V") };
    environment->DeleteLocalRef(activityClass);

    if(!setVolumeControlStream)
    {
        environment->ExceptionClear(); //the lookup failed with an exception pending
        return;
    }

    environment->CallVoidMethod(currentActivity->clazz, setVolumeControlStream, 3);

    if(environment->ExceptionCheck())
        environment->ExceptionClear();
}

JNIEnv* PlatformBridge::Android::GetJniEnvironment()
{
    if(!currentActivity)
        return nullptr;

    if(!currentActivity->vm)
        return nullptr;

    //A thread stays attached once it was. The app's own thread lives as long as the app
    JNIEnv* environment { nullptr };

    if(JNI_OK == currentActivity->vm->GetEnv(reinterpret_cast<void**>(&environment), JNI_VERSION_1_6))
        return environment;

    if(JNI_OK != currentActivity->vm->AttachCurrentThread(&environment, nullptr))
        return nullptr;

    return environment;
}