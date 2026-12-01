#include "FileSystem.hpp"
#include <array>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

void PlatformBridge::FileSystem::refreshRoots()
{
    _roots.clear();
    _roots.push_back(Root
        {
            ._Path = std::filesystem::path("/"),
            ._Label = {},
            ._Kind = RootKind::Fixed
        });

    // device, mount point, file system type, options. Spaces in the mount point are written as \040 (32 in base 8)!
    std::ifstream mounts { "/proc/self/mounts" };
    std::string line {};

    while(std::getline(mounts, line))
    {
        std::istringstream fields { line };
        std::string
            device {},
            escapedMountPoint {},
            type {};

        if(!(fields >> device >> escapedMountPoint >> type))
            continue;

        std::string mountPoint {};

        for(size_t index { 0 }; index < escapedMountPoint.size(); ++index)
        {
            const bool isEscape { '\\' == escapedMountPoint[index] && index + 3 < escapedMountPoint.size() };

            if(!isEscape)
            {
                mountPoint.push_back(escapedMountPoint[index]);
                continue;
            }

            mountPoint.push_back(static_cast<char>(std::stoi(escapedMountPoint.substr(index + 1, 3), nullptr, 8)));
            index += 3;
        }

        //Mounted volumes are what a user browses. the system's own mounts are left out
        const bool
            isMedia { mountPoint.starts_with("/media/") || mountPoint.starts_with("/run/media/") },
            isMnt { mountPoint.starts_with("/mnt/") },
            isNetwork { type == "nfs" || type == "nfs4" || type == "cifs" || type == "smb3" || type == "fuse.sshfs" };

        if(!isMedia && !isMnt && !isNetwork)
            continue;

        RootKind kind { RootKind::Other };

        if(isNetwork)
            kind = RootKind::Network;
        else if(isMedia)
            kind = RootKind::Removable;

        const std::filesystem::path path { mountPoint };
        const std::u8string label { path.filename().u8string() };

        _roots.push_back(Root
        {
            ._Path = path,
            ._Label = std::string(label.begin(), label.end()),
            ._Kind = kind
        });
    }
}

void PlatformBridge::FileSystem::refreshKnownFolders()
{
    _knownFolders.fill({});
    const char* home { std::getenv("HOME") };

    if(!home)
        return;

    const std::filesystem::path homePath { home };
    _knownFolders[static_cast<size_t>(KnownFolder::Home)] = homePath;

    //In the order of KnownFolder (Folder's key and its name)
    const std::array<std::pair<std::string_view, std::string_view>, _knownFolderCount> folderKeys
    {{
        { "", "" },
        { "XDG_DESKTOP_DIR", "Desktop" },
        { "XDG_DOCUMENTS_DIR", "Documents" },
        { "XDG_DOWNLOAD_DIR", "Downloads" },
        { "XDG_MUSIC_DIR", "Music" },
        { "XDG_PICTURES_DIR", "Pictures" },
        { "XDG_VIDEOS_DIR", "Videos" }
    }};

    const char* configHome { std::getenv("XDG_CONFIG_HOME") };
    const std::filesystem::path configPath { configHome && '\0' != *configHome ? std::filesystem::path(configHome) : homePath / ".config" };

    //Lines like XDG_MUSIC_DIR="$HOME/Music"
    std::ifstream userDirs { configPath / "user-dirs.dirs" };
    std::string line {};

    while(std::getline(userDirs, line))
    {
        const size_t equals { line.find('=') };

        if(line.starts_with('#') || std::string::npos == equals)
            continue;

        const std::string_view key { std::string_view(line).substr(0, equals) };
        std::string_view value { std::string_view(line).substr(equals + 1) };

        if(2 <= value.size() && '"' == value.front() && '"' == value.back())
            value = value.substr(1, value.size() - 2);

        //Set to home itself, a folder is turned off
        if(value == "$HOME" || value == "$HOME/")
            continue;

        const std::filesystem::path folder { value.starts_with("$HOME/") ? homePath / value.substr(6) : std::filesystem::path(value) };

        for(size_t index { 1 }; index < _knownFolderCount; ++index)
        {
            if(folderKeys[index].first == key)
                _knownFolders[index] = folder;
        }
    }

    for(size_t index { 1 }; index < _knownFolderCount; ++index)
    {
        if(!_knownFolders[index].empty())
            continue;

        const std::filesystem::path fallback { homePath / folderKeys[index].second };
        std::error_code error {};

        if(std::filesystem::is_directory(fallback, error))
            _knownFolders[index] = fallback;
    }
}

bool PlatformBridge::FileSystem::RequestSharedStorageAccess()
{
    return true;
}