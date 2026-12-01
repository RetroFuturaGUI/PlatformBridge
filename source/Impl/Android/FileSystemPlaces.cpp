// The shared storage every app sees as /storage/emulated/0 (the user's Music, Download, Pictures, ...), and
// removable storage beside it under /storage. The rest of FileSystem.cpp it shares with Linux. An app reaches the media in
// them only once the user allowed it (RequestSharedStorageAccess)
#include "FileSystem.hpp"
#include "Android.hpp"
#include <android/api-level.h>
#include <android/native_activity.h>
#include <array>
#include <cstdlib>
#include <string_view>
#include <vector>

namespace
{
    /// @brief The shared storage: what EXTERNAL_STORAGE names (/sdcard), followed to its folder
    std::filesystem::path sharedStorage()
    {
        const char* external { std::getenv("EXTERNAL_STORAGE") };
        std::error_code error {};
        const std::filesystem::path named { external && '\0' != *external ? external : "/storage/emulated/0" };
        const std::filesystem::path followed { std::filesystem::canonical(named, error) };
        return error ? named : followed;
    }

    /// @brief The permissions that let the app read the user's media: one per kind of media from Android 13 (API 33), one for all of shared storage before
    std::vector<std::string_view> mediaPermissions()
    {
        if(33 <= android_get_device_api_level())
            return { "android.permission.READ_MEDIA_AUDIO", "android.permission.READ_MEDIA_IMAGES", "android.permission.READ_MEDIA_VIDEO" };

        return { "android.permission.READ_EXTERNAL_STORAGE" };
    }
}

void PlatformBridge::FileSystem::refreshRoots()
{
    _roots.clear();
    const std::filesystem::path shared { sharedStorage() };
    _roots.push_back(Root { ._Path = shared, ._Label = "Internal storage", ._Kind = RootKind::Fixed });

    //An SD card or USB stick shows as /storage/<its id> beside emulated/ and self/, the system's own
    std::error_code error {};

    for(const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator { "/storage", error })
    {
        const std::string name { entry.path().filename().string() };

        if("emulated" == name || "self" == name || !entry.is_directory(error))
            continue;

        _roots.push_back(Root { ._Path = entry.path(), ._Label = name, ._Kind = RootKind::Removable });
    }
}

void PlatformBridge::FileSystem::refreshKnownFolders()
{
    _knownFolders.fill({});
    const std::filesystem::path shared { sharedStorage() };
    _knownFolders[static_cast<size_t>(KnownFolder::Home)] = shared;

    //In the order of KnownFolder after Home, as Android names them in shared storage. It has no desktop
    const std::array<std::string_view, _knownFolderCount> folderNames { "", "", "Documents", "Download", "Music", "Pictures", "Movies" };

    for(size_t index { 1 }; index < _knownFolderCount; ++index)
    {
        if(folderNames[index].empty())
            continue;

        const std::filesystem::path folder { shared / folderNames[index] };
        std::error_code error {};

        if(std::filesystem::is_directory(folder, error))
            _knownFolders[index] = folder;
    }
}

bool PlatformBridge::FileSystem::RequestSharedStorageAccess()
{
    ANativeActivity* activity { Android::GetActivity() };

    if(!activity)
        return false;

    JNIEnv* environment { Android::GetJniEnvironment() };

    if(!environment)
        return false;

    jclass activityClass { environment->GetObjectClass(activity->clazz) };
    const jmethodID
        checkSelfPermission { environment->GetMethodID(activityClass, "checkSelfPermission", "(Ljava/lang/String;)I") },
        requestPermissions { environment->GetMethodID(activityClass, "requestPermissions", "([Ljava/lang/String;I)V") };
    std::vector<jstring> missing {};

    for(const std::string_view permission : mediaPermissions())
    {
        jstring name { environment->NewStringUTF(std::string(permission).c_str()) };

        //PackageManager.PERMISSION_GRANTED is 0
        if(0 == environment->CallIntMethod(activity->clazz, checkSelfPermission, name))
        {
            environment->DeleteLocalRef(name);
            continue;
        }

        missing.push_back(name);
    }

    if(missing.empty())
    {
        environment->DeleteLocalRef(activityClass);
        return true;
    }

    //Shows Android's prompt. The answer comes later, and the explorer lists what it may read once it opens a folder again
    jclass stringClass { environment->FindClass("java/lang/String") };
    jobjectArray names { environment->NewObjectArray(static_cast<jsize>(missing.size()), stringClass, nullptr) };

    for(size_t index { 0 }; index < missing.size(); ++index)
    {
        environment->SetObjectArrayElement(names, static_cast<jsize>(index), missing[index]);
        environment->DeleteLocalRef(missing[index]);
    }

    environment->CallVoidMethod(activity->clazz, requestPermissions, names, 1);

    if(environment->ExceptionCheck())
        environment->ExceptionClear();

    environment->DeleteLocalRef(names);
    environment->DeleteLocalRef(stringClass);
    environment->DeleteLocalRef(activityClass);
    return false;
}