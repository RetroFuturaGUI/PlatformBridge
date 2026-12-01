// Android starts every app from the system's app_process, so /proc/self/exe names that, not the app. The app's files are
// unpacked into its own folder at start (SetAppFolder), which stands in for the program's folder
#include "Paths.hpp"
#include <unistd.h>

namespace
{
    std::filesystem::path appFolder {};
}

void PlatformBridge::Paths::Refresh()
{
    setExecutablePath();
    setWorkingDir();
}

void PlatformBridge::Paths::SetAppFolder(const std::filesystem::path& folder)
{
    appFolder = folder;
    setExecutablePath();
}

std::string PlatformBridge::Paths::GetExecutablePath()
{
    return _exePath.string();
}

const std::filesystem::path PlatformBridge::Paths::GetExecutablePathFSPath()
{
    return _exePath;
}

std::filesystem::path PlatformBridge::Paths::GetModuleFolder()
{
    return _exePath.parent_path();
}

std::string PlatformBridge::Paths::GetWorkingDir()
{
    return _workingDir;
}

const char* PlatformBridge::Paths::GetWorkingDirCstr()
{
    return _workingDir.c_str();
}

void PlatformBridge::Paths::SetWorkingDir(const char* dir)
{
    if(!dir)
        return;

    chdir(dir);
    setWorkingDir();
}

void PlatformBridge::Paths::setExecutablePath()
{
    //A program name inside the app's folder, so the folder of "the program" is the app's
    _exePath = appFolder / "app";
}

void PlatformBridge::Paths::setWorkingDir()
{
    char buffer[1024];

    if(!getcwd(buffer, sizeof(buffer)))
        return;

    _workingDir = std::string(buffer);
}
