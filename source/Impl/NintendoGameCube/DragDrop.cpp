// There is no other program to drag files to or from
#include "DragDrop.hpp"

bool PlatformBridge::DragDrop::CanDragFilesOut()
{
    return false;
}

PlatformBridge::DragDrop::DropEffect PlatformBridge::DragDrop::DragFilesOut(const std::vector<std::filesystem::path>&, const bool)
{
    return DropEffect::None;
}

bool PlatformBridge::DragDrop::CanTakeDrops()
{
    return false;
}

bool PlatformBridge::DragDrop::RegisterDropTarget(void*, DropTargetEvents)
{
    return false;
}

void PlatformBridge::DragDrop::RevokeDropTarget(void*)
{
}