/* The files of whatever device the program opened (an SD card, ...). The console has no places of its own: no drives, no
   user folders and no trash
*/
#include "FileSystem.hpp"

void PlatformBridge::FileSystem::Refresh()
{
    refreshRoots();
    refreshKnownFolders();
}

const std::vector<PlatformBridge::FileSystem::Root>& PlatformBridge::FileSystem::GetRoots()
{
    return _roots;
}

const std::filesystem::path& PlatformBridge::FileSystem::GetKnownFolder(const KnownFolder folder)
{
    return _knownFolders[static_cast<size_t>(folder)];
}

void PlatformBridge::FileSystem::refreshRoots()
{
    _roots.clear();
}

void PlatformBridge::FileSystem::refreshKnownFolders()
{
    _knownFolders.fill({});
}

bool PlatformBridge::FileSystem::RequestSharedStorageAccess()
{
    return true; //nothing to ask for
}

bool PlatformBridge::FileSystem::ListDirectory(const std::filesystem::path& directory, std::vector<Entry>& entriesOut, std::error_code& errorOut, std::stop_token stop)
{
    entriesOut.clear();
    errorOut.clear();
    std::filesystem::directory_iterator entries { directory, errorOut };

    if(errorOut)
        return false;

    for(; std::filesystem::directory_iterator {} != entries; entries.increment(errorOut))
    {
        if(errorOut || stop.stop_requested())
            return false;

        //What can't be requested stays empty. The entry is listed all the same
        std::error_code error {};
        const bool isDirectory { entries->is_directory(error) };
        const bool isFile { entries->is_regular_file(error) };
        const std::uintmax_t size { isFile ? entries->file_size(error) : 0 };
        const std::string name { entries->path().filename().string() };
        entriesOut.push_back(Entry
        {
            ._Path = entries->path(),
            ._Kind = isDirectory ? EntryKind::Directory : isFile ? EntryKind::File : EntryKind::Other,
            ._Size = error ? 0 : static_cast<uint64_t>(size),
            ._LastWriteTime = entries->last_write_time(error),
            ._IsHidden = name.starts_with('.'),
            ._IsOnlineOnly = false
        });
    }

    return !errorOut;
}

void PlatformBridge::FileSystem::CancelThreadIo(std::thread::native_handle_type)
{
}

PlatformBridge::FileSystem::TrashResult PlatformBridge::FileSystem::MoveToTrash(const std::filesystem::path&, std::error_code&)
{
    return TrashResult::NotTrashable;
}

bool PlatformBridge::FileSystem::RestoreFromTrash(const std::filesystem::path&, std::filesystem::path&, std::error_code&)
{
    return false;
}

PlatformBridge::FileSystem::CloudHydration PlatformBridge::FileSystem::GetCloudHydration(const std::filesystem::path&)
{
    return CloudHydration::Partial;
}

bool PlatformBridge::FileSystem::IsSameVolume(const std::filesystem::path& first, const std::filesystem::path& second)
{
    return first.root_name() == second.root_name();
}

//Nothing reports changes to a folder

PlatformBridge::FileSystem::DirectoryWatcher::~DirectoryWatcher()
{
}

bool PlatformBridge::FileSystem::DirectoryWatcher::Watch(const std::filesystem::path&, std::error_code& errorOut)
{
    errorOut = std::make_error_code(std::errc::not_supported);
    return false;
}

void PlatformBridge::FileSystem::DirectoryWatcher::Stop()
{
}

bool PlatformBridge::FileSystem::DirectoryWatcher::HasChanged()
{
    return false;
}

bool PlatformBridge::FileSystem::DirectoryWatcher::IsWatching() const
{
    return false;
}