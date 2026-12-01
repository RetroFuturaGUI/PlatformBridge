/* Android app's activity, which PlatformBridge's Android side reaches Java through (JNI): the permissions, and later
   the keyboard and the clipboard. The app hands it over as it starts (RetroFuturaGUI's android_main)
*/
#pragma once
#if defined(TARGET_PLATFORM_ANDROID)
#include <jni.h>

struct ANativeActivity;

namespace PlatformBridge::Android
{
    void SetActivity(ANativeActivity* activity);

    /// @brief The activity, or nullptr before the app handed it over
    ANativeActivity* GetActivity();

    /// @brief The calling thread's JNI environment, the thread attached to Java the first time, or nullptr without an activity
    JNIEnv* GetJniEnvironment();

    /// @brief Has the volume keys set the media volume while the app is in front, whether it plays or not, as a player's do. Without it they set the ringer's while nothing plays
    void UseMediaVolume();
}
#endif