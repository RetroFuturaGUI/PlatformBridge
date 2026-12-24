# PlatformBridge
A cross-platform API wrapper to be compiled to static libraries

## As a program
Built with `-DTARGET_TYPE=executable`, PlatformBridge runs one command and exits, starting only the part it needs:
- `PlatformBridge fonts --json` — Prints the installed fonts as a JSON array, one object per face: `family`, `style`, `weight` (100 to 900), `slant` (`Roman`, `Italic` or `Oblique`), `path` and `faceIndex`.
- `PlatformBridge fonts --benchmark` — Prints how long reading the installed fonts takes, with Arial's faces and their Unicode ranges.

## Usage

### Initialization
- `PlatformBridge::Input::Refresh()` — Refreshes the input capture routine.  
  **Returns:** `void`  
  **Notes:** Must be called before using the module.

### Monitors
- `PlatformBridge::MonitorInfo` — One connected monitor in desktop coordinates (pixels, the origin at the primary monitor's top-left, y running down): `_Name` (the system's name, such as `\\.\DISPLAY1` on Windows or `DP-1` on X11), `_X`, `_Y`, `_Width`, `_Height`, the work area without taskbars and panels (`_WorkX`, `_WorkY`, `_WorkWidth`, `_WorkHeight`), `_ScalingFactor`, `_RefreshRate` (Hz, 0 when unknown) and `_IsPrimary`.

- `PlatformBridge::Monitors::Refresh()` — Reads the connected monitors anew; call it after one was added, removed or rearranged.

- `const std::vector<MonitorInfo>& PlatformBridge::Monitors::GetMonitors()` — Returns the connected monitors, reading them the first time.

- `const MonitorInfo* PlatformBridge::Monitors::GetPrimaryMonitor()` — Returns the primary monitor, or the first one when none is marked primary; `nullptr` when none was found. **Notes:** On Linux the monitors come from XRandR (`XRRGetMonitors`, refresh rates from each monitor's current mode), the work area from the window manager's `_NET_WORKAREA` clipped to each monitor, and the scaling from `Xft.dpi`; PlatformBridge links libXrandr there. Never compiled here.

### NativeWindow
- `PlatformBridge::NativeWindow::SetOwner(window, owner)` — Makes `owner` the owner of `window`, which then stays above it and minimizes with it; on Windows it also loses its taskbar button. Linux: `SetOwner(display, window, owner)` through `XSetTransientForHint`.

- `PlatformBridge::NativeWindow::ShowInTaskbar(window, show)` — Gives a window a taskbar button or takes it away (on Windows a tool window, so it also stays out of Alt+Tab). Set it before the window first shows; on Windows a shown window is hidden and shown again around the change. **Notes:** On Linux `ShowInTaskbar(display, window, show)` sets `_NET_WM_STATE_SKIP_TASKBAR`, in the window's own state list before it is mapped and through the window manager after. Never compiled here.

### Fonts
- `PlatformBridge::Fonts` — Provides access to installed font metadata such as family name, style, weight, slant, path, and Unicode coverage.

- `PlatformBridge::Fonts::FontProperty` — Represents one discovered font entry with its name, path, style, and formatting attributes.

- `PlatformBridge::Fonts::Refresh()` — Refreshes the cached font information from the current platform.

- `PlatformBridge::Fonts::GetFontProperties()` — Returns the cached list of discovered font properties.

### Clipboard
#### Enums:
ClipboardDatatype (int32_t):
- Unknown
- Text
- Bitmap

ClipboardErrorCode (uint32_t):
- Success
- OpenClipboardFailed
- EmptyClipboardFailed
- SetClipboardDataFailed
- GetClipboardDataFailed
- CloseClipboardFailed
- NoMatchingRequestedDatatype
- NoDataAvailable
- UnsupportedDatatype
- ClipboardDataEmpty

FileOperation (uint32_t):
- Copy
- Cut

Functions

- `PlatformBridge::Clipboard` — Provides read/write access to the system clipboard. **Notes:** Linux has no system clipboard here yet: text and files are copied and pasted inside the app only (untested).

- `PlatformBridge::Clipboard::CopyToClipboard(const PlatformBridge::Clipboard::ClipboardDatatype type, const void* dataIn, const size_t size)` — Writes data of the given type to the system clipboard. **Parameters:** `type` is the datatype of `dataIn` (currently only `Text` is supported, expected as UTF-32/`char32_t`); `dataIn` is a pointer to the raw data; `size` is the size of `dataIn` in bytes. **Returns:** A `ClipboardErrorCode` (`Success` on success).

- `PlatformBridge::Clipboard::PasteFromClipboard(const PlatformBridge::Clipboard::ClipboardDatatype type, void*& dataOut, size_t* sizeOut)` — Reads data of the given type from the system clipboard. **Parameters:** `type` is the requested datatype (currently only `Text` is supported, returned as UTF-32/`char32_t`); `dataOut` is set to point at the internal data buffer; `sizeOut` is set to the size of the returned data in bytes. **Notes:** `dataOut` remains valid until the next call on `PasteFromClipboard`, call on`ClearClipboardDataBuffer()`, or on termination of the your program. **Returns:** A `ClipboardErrorCode` (`Success` on success).

- `PlatformBridge::Clipboard::ClearClipboardDataBuffer()` — Clears the internal buffer used to hold data retrieved via `PasteFromClipboard()`.

- `PlatformBridge::Clipboard::CopyFilesToClipboard(const std::vector<std::filesystem::path>& paths, const FileOperation operation)` — Puts files and folders on the clipboard to be pasted, copied or moved. **Notes:** On Windows as `CF_HDROP` with a "Preferred DropEffect", the way Windows Explorer puts them there, so either side pastes what the other copied or cut. **Returns:** A `ClipboardErrorCode` (`Success` on success).

- `PlatformBridge::Clipboard::PasteFilesFromClipboard(std::vector<std::filesystem::path>& pathsOut, FileOperation& operationOut)` — Reads the files and folders on the clipboard, and whether they were copied or cut; without an effect they count as copied. **Returns:** `NoMatchingRequestedDatatype` when the clipboard holds no files, `Success` otherwise.

- `PlatformBridge::Clipboard::HasFilesOnClipboard()` — Returns whether the clipboard holds files or folders. Cheap enough to poll once per frame.

- `PlatformBridge::Clipboard::ClearCutFiles(const std::vector<std::filesystem::path>& paths)` — Empties the clipboard if it still holds exactly these files, cut, so a cut pasted and moved can't be pasted again; anything cut or copied since stays.

### DragDrop
#### Enums:
DropEffect (uint32_t):
- None (cancelled, dropped where nothing takes files, or moved by the target itself, which reports it so)
- Copy
- Move
- Link

Functions

- `PlatformBridge::DragDrop` — Drags files out of the app, onto the system's file manager or any program that takes dropped files. Dropping files *onto* a window is GLFW's part (`glfwSetDropCallback`).

- `PlatformBridge::DragDrop::CanDragFilesOut()` — Returns whether files can be dragged out on this platform: `true` on Windows, `false` on Linux for now.

- `PlatformBridge::DragDrop::DragFilesOut(const std::vector<std::filesystem::path>& paths, const bool allowsMove)` — Drags the files with the system's drag image until the mouse button comes up or Escape cancels; the program dropped on copies or moves them itself. **Parameters:** `allowsMove` lets the target move the files away; copying and linking are always allowed. **Notes:** Blocks meanwhile, since the system runs the drag in a loop of its own, so the app's windows don't draw until the drop; call it on the windows' thread, while the button is held. All files must lie in one folder. On Windows the files become Shell items whose data object carries every format a target may ask for, and `SHDoDragDrop` runs the drag with the Shell's drop source; OLE is initialized on the calling thread the first time. **Returns:** What the target reports doing, `None` on Linux.

### Paths
- `PlatformBridge::Paths` — Exposes the executable and working-directory locations in a cross-platform way.

- `PlatformBridge::Paths::Refresh()` — Refreshes the cached executable and working-directory values.

- `PlatformBridge::Paths::GetExecutablePath()` — Returns the executable path as a string.

- `PlatformBridge::Paths::GetExecutablePathFSPath()` — Returns the executable path as a filesystem path object.

- `std::filesystem::path PlatformBridge::Paths::GetModuleFolder()` — Returns the folder of the program or library PlatformBridge is built into: a library's own folder, not the one of the program that loaded it. Helper programs shipped beside it lie there.

- `PlatformBridge::Paths::GetWorkingDir()` — Returns the current working directory as a string.

- `PlatformBridge::Paths::GetWorkingDirCstr()` — Returns the current working directory as a C-string.

- `PlatformBridge::Paths::SetWorkingDir()` — Updates the working directory used by the application.

### ChildProcess
- `PlatformBridge::ChildProcess` — A program started with pipes to its standard input and output. With every restriction it's for work kept out of this process, so a crash or a malicious file there leaves this process running; with none it runs with this process's own rights, administrator rights included when this process has them.

#### Enums:
`ChildProcess::ChildProcessFlags` (a mask; `ChildProcess::HasFlag` tests it):
- None — this process's own rights
- LowIntegrity — low integrity, with the Administrators group only denying and every privilege removed: it reads files but can't change the user's, also when this process runs elevated
- NoChildProcesses — it can't start programs of its own
- MemoryLimit — 1 GB of memory at most
- EndsWithThisProcess — it ends with this process, however that ends, and with the ChildProcess object; without it, it may outlive both
- Sandboxed — all four

#### Methods:
- `bool Start(const std::filesystem::path& program, ChildProcessFlags flags, const Arguments&... arguments)` — Starts the program with any number of arguments that convert to `std::string_view` (UTF-8), without a window, its error output going nowhere. The arguments reach it exactly as given and no shell sees them, but other processes can read a command line, so secrets go through `Write`. A restriction Windows refuses is left out rather than failing the start.
- `void Stop()` — Ends the program at once.
- `bool IsRunning() const`
- `bool Write(std::span<const std::uint8_t> data)` — Writes all of it to the program's standard input; false once the program ended.
- `bool Read(std::span<std::uint8_t> data, std::chrono::milliseconds timeout)` — Reads exactly that many bytes from its standard output; false when it ended first, or after the timeout, when it's stopped since it hangs.

**Notes:** The restrictions are Windows' (a restricted low-integrity token, and a job object for the rest). On Linux the program is started with `posix_spawn` and only kept apart; that side has never been compiled.

### FileSystem
#### Enums:
EntryKind (uint32_t):
- File
- Directory
- Other

RootKind (uint32_t):
- Fixed
- Removable
- Optical
- Network
- Other

KnownFolder (uint32_t):
- Home
- Desktop
- Documents
- Downloads
- Music
- Pictures
- Videos

TrashResult (uint32_t):
- Moved
- NotTrashable (the bin can't take the item, which stays where it is)
- Failed

Functions

- `PlatformBridge::FileSystem` — Lists folders and finds the places browsing starts from: drives or mounted volumes, and the user's known folders; moves items to the recycle bin and back.

- `PlatformBridge::FileSystem::Entry` — One file or folder in a listed folder: its path, kind, size, last write time and whether it is hidden (the hidden attribute on Windows, a leading `.` on Linux). `_IsOnlineOnly` marks a cloud file whose content isn't on this computer - a Cloud Files placeholder of OneDrive or kDrive, or a file moved to slow storage (`FILE_ATTRIBUTE_RECALL_ON_DATA_ACCESS`, `RECALL_ON_OPEN`, `OFFLINE`) - which downloads in full once read, so a thumbnail had better not read it. Always false on Linux.

- `PlatformBridge::FileSystem::Root` — A drive on Windows (`C:\`), or on Linux the file system root and the volumes mounted under `/media`, `/run/media` and `/mnt`, plus network shares. **Notes:** On Windows only fixed drives get a label, because asking an empty card reader or disc drive errors and a network drive can stall.

- `PlatformBridge::FileSystem::Refresh()` — Re-reads the roots and known folders. Call it again to pick up drives plugged in since.

- `PlatformBridge::FileSystem::GetRoots()` — Returns the roots found by the last `Refresh()`.

- `PlatformBridge::FileSystem::GetKnownFolder(const PlatformBridge::FileSystem::KnownFolder folder)` — Returns the given known folder: `SHGetKnownFolderPath` on Windows, `$HOME` and the user-dirs file on Linux. **Returns:** An empty path when the platform has no such folder.

- `PlatformBridge::FileSystem::ListDirectory(const std::filesystem::path& directory, std::vector<Entry>& entriesOut, std::error_code& errorOut)` — Lists the files and folders in `directory`, without `.` and `..`, and never throws. **Parameters:** `entriesOut` is cleared, then filled in the order the platform returns the entries; `errorOut` is set when the folder can't be listed. **Notes:** On Windows a drive without a disc or card fails with an error instead of showing a system message box. **Returns:** `false` when the folder can't be listed.

- `PlatformBridge::FileSystem::DirectoryWatcher` — Watches one folder for changes to what it holds: entries added, removed or renamed, their sizes, write times and attributes, not the contents of its subfolders. `Watch(directory, errorOut)` starts on a folder instead of the one before, `Stop()` ends it, and `HasChanged()`, polled once per frame, never waits and reports any number of changes since the last call as one. **Notes:** `FindFirstChangeNotificationW` on Windows, `inotify` on Linux (untested). When the folder itself is deleted or moved, `HasChanged()` returns true once more and the watch ends (`IsWatching()` turns false).

- `PlatformBridge::FileSystem::MoveToTrash(const std::filesystem::path& path, std::error_code& errorOut)` — Moves a file or folder to the recycle bin on Windows, or to the trash in the home folder on Linux. Never shows a dialog and never deletes permanently: an item the bin can't take is left alone (`NotTrashable`), so the caller can ask first. **Notes:** On Windows through the Shell (`IFileOperation`, COM initialized on the calling thread for the call). The Shell would delete an item bigger than its volume's bin without a word, so the size is checked against the bin's limit first (`MaxCapacity` under the volume's `BitBucket` key, or Windows' default); a drive without a bin is caught by the Shell's own check. On Linux only items on the home folder's file system go (untested). Blocks until done, so call it off the main thread. **Returns:** `Moved`, `NotTrashable`, or `Failed` with `errorOut` set.

- `PlatformBridge::FileSystem::RestoreFromTrash(const std::filesystem::path& originalPath, std::filesystem::path& restoredPathOut, std::error_code& errorOut)` — Puts back the item most recently moved to the bin from this path. A name taken there meanwhile gets a free one (`FreeName`), and a folder it was in that went too is made again. **Notes:** On Windows it finds the item by the bin's "Original Location" and file name through the Shell, moves it back with `IFileOperation`, and removes the record the move leaves behind; on Linux by the `.trashinfo` files (untested). **Returns:** `false`, with `no_such_file_or_directory` when the bin holds nothing from this path.

- `PlatformBridge::FileSystem::FreeName(const std::filesystem::path& wanted, const bool isFolder)` — Returns the path as it is when nothing is there, otherwise "Name (2).ext", "Name (3).ext" and so on; a folder's number goes at the end of its name.

- `PlatformBridge::FileSystem::IsSameVolume(const std::filesystem::path& first, const std::filesystem::path& second)` — Returns whether two existing files or folders lie on the same volume, by the volume's serial number on Windows and the device on Linux, so mount points and subst drives count as the volume they show. **Notes:** Windows reports renaming a folder onto another volume as access denied, not as a different device, so ask this instead of reading the error. **Returns:** `true` when it can't tell.

### Input
#### Enums:
KeyPressState (uint32_t):
- Release
- Press
- Repeat

KeyboardUseState (uint32_t):
- KeyReleased,
- KeyPressed,
- SameKEyPressed

Functions

- `void PlatformBridge::Input::Refresh()` — Refreshes and restarts the input capture routine. This is only needed after a refresh; the initial setup is handled by `PlatformBridge::RefreshPlatformBridge()`.

- `void PlatformBridge::Input::Stop()` — Stops the input capture routine. This is recommended when PlatformBridge is no longer needed.

- `void PlatformBridge::Input::NewFrame()` — Hands over what arrived since the last call: the typed text, the wheel, the pinch and the key strokes. **Notes:** Call it once per frame on the windows' thread, before anything reads them; until the next call every read returns the same values. On Windows the first call installs a message hook (`WH_GETMESSAGE`) on the calling thread, which sees the wheel and touch gestures of all its windows, so no window needs registering. On Linux the key thread collects into pending values under the lock and this copies them over (untested).

- `const std::string& PlatformBridge::Input::GetInputString()` — Returns the text typed during the last frame, in UTF-8, with the system's repeats of held keys. Backspace and Enter are in it as `\b` and `\r`, in the order they were typed. **Notes:** Every character typed between two `NewFrame` calls is kept, however many there are. Only `NewFrame` writes the buffer, on the readers' thread, so the reference is safe to hold until the next call.

WheelDelta, the wheel's turn during a frame in notches (1 per detent, fractions from touchpads and free-spinning wheels):
- `float _X` — to the right: tilting wheels, two-finger swipes, and a vertical wheel turned with Shift held (toward the user scrolls right, as in most programs)
- `float _Y` — away from the user, which scrolls up

- `WheelDelta PlatformBridge::Input::GetWheelDelta()` — Returns how far the wheel turned during the last frame, over any of the app's windows. **Notes:** A wheel turned with Ctrl held counts as a pinch instead. Windows: `WM_MOUSEWHEEL` and `WM_MOUSEHWHEEL`, which go to the window under the mouse, or to the focused one when "Scroll inactive windows" is off. Linux: buttons 4 to 7 of the window keys go to (untested).

- `float PlatformBridge::Input::GetPinchScale()` — Returns the factor two fingers spread apart by during the last frame: above 1 apart, below 1 together, 1 for none. **Notes:** On Windows, a touchscreen's pinch (`WM_GESTURE` zoom, from the distance between the fingers), a precision touchpad's (which Windows sends as Ctrl+wheel), and a mouse wheel turned with Ctrl, as browsers zoom with it; a Ctrl+wheel notch is a factor of 1.2. On Linux only Ctrl+wheel; touchpad and touchscreen gestures need XInput 2.4.

- `uint32_t PlatformBridge::Input::GetWheelScrollLines()` — Returns how many lines one notch of the wheel scrolls, as the system is set: 3 unless changed, 0 when it scrolls a page per notch. Always 3 on Linux.

- `uint32_t PlatformBridge::Input::GetKeyStrokeCount(const uint32_t key)` — Returns how often a key went down during the last frame, the system's repeats while it is held included, so a held arrow key moves as fast as the user's keyboard settings say, whatever the frame rate. **Notes:** Every system supported so far repeats held keys itself; one that doesn't would need the repeats made in PlatformBridge, from the frames or the time since the key went down.

- Linux: `void SetActiveWindow(const uint64_t window)` — Sets the active window to capture input from. **Parameters:** `window` is the X11 window ID.

- Windows: `void SetActiveWindow(HWND window)` — Sets the active window to capture input from. **Parameters:** `window` is the Win32 window handle.

- Linux: `void SetActiveDisplay(void* display)` — Sets the active display where the active window is located. **Parameters:** `display` is the X11 display pointer.

- Linux: `void* GetActiveDisplay()` — Returns the active display pointer.

- Linux: `uint64_t GetActiveWindowID()` — Returns the active window ID.

- `KeyPressState PlatformBridge::Input::GetKeyPressState()` — Returns the current keyboard press state.

- `KeyboardUseState PlatformBridge::Input::GetKeyboardUseState()` — Returns the current keyboard usage state. **Notes:** KeyReleased only once no key is held. Letting go of the last key pressed clears the last key (`GetLastKeySym`); letting go of another one, like Shift, leaves it alone.

- `bool PlatformBridge::Input::IsKeyDown(const uint32_t key)` — Returns whether a key is held, of all the keys held at once, not only the last one pressed, so modifier combinations like Ctrl+C can be checked. Knows the keys that reached the app's key window.

- `uint32_t PlatformBridge::Input::GetKeyPressCount(const uint32_t key)` — Returns how many times a key went from up to down since input capture started. Comparing it with the count seen before tells every separate press apart, even when it's polled too rarely to see the release in between; a held key's repeats don't count.

- `bool PlatformBridge::Input::IsKeyPhysicallyDown(const uint32_t key)` — Asks the system whether a key is down right now, whichever window or program has the keys (`GetAsyncKeyState` on Windows, `XQueryKeymap` on Linux, untested). The held keys PlatformBridge tracks only include those that reached the app's key window; this is for moments they can't, like a drop from another program. When the keys move to another of the app's windows, or it gets the focus, held keys the system reports up are let go, so a key released in between doesn't stay held.

- `std::chrono::milliseconds PlatformBridge::Input::GetDoubleClickTime()` — Returns the longest time between the two presses of a double-click: the system setting on Windows, 400 ms on Linux.

### Cursor
#### Enums:
CursorIcon (uint32_t), in CursorIcon.hpp, which leaves out windows.h so widget headers can name an icon:
- Arrow
- Text
- Hand
- Crosshair
- ResizeHorizontal
- ResizeVertical
- ResizeTopLeftBottomRight
- ResizeTopRightBottomLeft
- Move
- NotAllowed
- Wait

Functions

- Windows: `void PlatformBridge::Cursor::SetIcon(HWND window, const CursorIcon icon)` — Shows the icon whenever the mouse is over the window, until another icon is set for it; call it when the icon changes. **Notes:** Uses the system's shared cursors. The window gets a subclass (`SetWindowSubclass`) that answers `WM_SETCURSOR`, since GLFW answers it too and would put its own cursor back on every mouse move; the subclass removes itself when the window is destroyed. If the mouse is already over the window, the icon changes at once.

- Linux: `void PlatformBridge::Cursor::SetIcon(void* display, const uint64_t window, const CursorIcon icon)` — The same for an X11 window (`XDefineCursor`). **Parameters:** `display` is the display connection the window was made on (GLFW's `glfwGetX11Display()`). **Notes:** Takes the icon from the desktop's cursor theme through Xcursor, falling back to X11's own cursors, which lack the diagonal resize arrows and use corner arrows instead. Untested.


ToDo: Window: get active window HWND

### GameCube
Built with devkitPro's `GameCube.cmake`, PlatformBridge is a static library for the console.
- `PlatformBridge::Controllers` reads the four controller ports: `GetGameCubeController` with every button, stick and trigger, and the generic controller by position (A South, B West, X East, Y North).
- `PlatformBridge::Monitors::SetScreen(width, height, scalingFactor)` — Tells it the picture's size, once the program has set the video mode.
- There is no keyboard, mouse, clipboard of a system, drag and drop, installed font or child process: those functions return nothing or `false`.
