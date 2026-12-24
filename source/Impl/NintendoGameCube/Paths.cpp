// A program doesn't learn where it was started from, so its files' names start at the root folder of whatever device the program opened
#include "Paths.hpp"
#include <unistd.h>

void PlatformBridge::Paths::Refresh()
{
    setExecutablePath();
    setWorkingDir();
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

    //Without a device there is no folder to change to and the names stay as they are
    if(0 != chdir(dir))
        return;

    setWorkingDir();
}

void PlatformBridge::Paths::setExecutablePath()
{
    _exePath = "/app";
}

void PlatformBridge::Paths::setWorkingDir()
{
    char buffer[1024] {};

    if(!getcwd(buffer, sizeof(buffer)))
        return;

    _workingDir = std::string(buffer);
}