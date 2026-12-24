// A GameCube runs one program at a time, so none can be started
#include "ChildProcess.hpp"

PlatformBridge::ChildProcess::~ChildProcess()
{
}

bool PlatformBridge::ChildProcess::start(const std::filesystem::path&, const ChildProcessFlags, std::span<const std::string_view>)
{
    return false;
}

void PlatformBridge::ChildProcess::Stop()
{
}

bool PlatformBridge::ChildProcess::IsRunning() const
{
    return false;
}

bool PlatformBridge::ChildProcess::Write(std::span<const uint8_t>)
{
    return false;
}

bool PlatformBridge::ChildProcess::Read(std::span<std::uint8_t>, const std::chrono::milliseconds)
{
    return false;
}

void PlatformBridge::ChildProcess::closeHandles()
{
}