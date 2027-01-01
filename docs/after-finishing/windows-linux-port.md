# The Windows and Linux ports: the platform layer (2026-12-07)

> **Status 2026-12-07.** The platform layer of the Windows and Linux ports is written and **compiled**, and **never run**: the
> work was done on a Mac alone, so nothing here had been started once. The portable engine, the gamecode
> library, the host and every tool compile and link for Windows (mingw-w64, from the development Mac) and for Linux (clang and lld against
> a Debian 12 sysroot, from the development Mac). The program opens a window without a picture until a renderer backend is wired in (the
> Vulkan one, [vulkan-backend.md](vulkan-backend.md)); section 5 is the checklist for the person who has the machines, section 6 is
> every assumption nobody could check.
> Nothing in the game's behaviour changed: the macOS build is the one it was (section 7).
>
> **Linux was never run by anyone, and the maintainer has no Linux machine.** It is compiled (cross build) and that is all; there is no
> Linux ARM64 target and none is planned. **Windows** is the target that will be tried: first perhaps in a Windows on ARM virtual
> machine on the maintainer's Mac (it runs the x64 build through Windows' own emulation), then on a tester's real x64 PC. Section 5.0 is
> the tester's zip and the maintainer's own notes for the virtual machine.

## 1. What was done

| Job | Where | What it is |
|---|---|---|
| Folders | `Host/Platform/Windows/Folders.cpp`, `Host/Platform/Linux/Folders.cpp`, `Gear/Core/Portable.*` | Windows: the Known Folders (`SHGetKnownFolderPath`: `RoamingAppData`\zdecomp for saves and config, `RoamingAppData`\zdecomp\logs for the log files, so `%APPDATA%` holds both), `GetModuleFileNameW` for the program's folder. Linux: `$XDG_DATA_HOME` or `~/.local/share` + `zdecomp`, `$XDG_STATE_HOME` or `~/.local/state` + `zdecomp/logs`, `/proc/self/exe` |
| The window and its loop | `Host/Platform/Sdl/SdlWindow.*`, `SdlApp.cpp` | `Platform::run` and the rest of `Platform.h`'s window functions over SDL3 alone: `App.mm`'s loop with the Metal calls taken out. A `Presenter` (section 3) is what puts a picture in it |
| Audio | `Host/Platform/Sdl/SdlAudio.cpp` | `AudioOutput` on an SDL3 audio stream (SDL finds WASAPI, PipeWire, PulseAudio or ALSA); the start-up failures log the exe's XAudio2 lines as the CoreAudio output does |
| The fatal-error box | `Host/Platform/Sdl/SdlFatalBox.cpp` | `SDL_ShowSimpleMessageBox`; it was `FatalBox.cpp` in the macOS folder (moved: macOS now takes it from `Sdl/` too) |
| The folder picker | `Host/Platform/Sdl/SdlFolderDialog.cpp` | SDL3's native folder dialog, awaited with an event pump |
| Scale, frame pool, rumble, display modes | `SdlApp.cpp`, `SdlWindow.cpp` | `SDL_GetWindowDisplayScale`; the frame pool just calls its body; SDL's haptics and display list |
| Bench statistics | `Host/Platform/Windows/BenchStats.cpp`, `Host/Platform/Linux/BenchStats.cpp` | CPU time, memory and threads from the OS; retired instructions, energy and the allocation counts are 0 (`Bench.h`'s "unavailable") |
| The overlay's text | `Host/Overlay/FreeType/`, `TextBatch.h`, `TextCharacters.h` | FreeType 2.14.1 (fetched, static) and DejaVu Sans Mono 2.37 (fetched, embedded as a byte array); a glyph atlas laid out as the CoreText one is, handed to the backend as an RGBA texture and a quad list (section 3) |
| Loading the gamecode | `LyN/AiNative/DynamicLibrary.h`, `LibraryLoading.*` | `dlopen` on macOS and Linux, `LoadLibraryW` and `GetProcAddress` on Windows, in one header; the file is `rabbids.dll`, `librabbids.so` or `librabbids.dylib` (`GAMECODE_LIBRARY_FILE`) |
| Exporting the gamecode's three functions | `Abi/Library.h` (`ABI_LIBRARY_EXPORT`) | `__declspec(dllexport)` on Windows, default visibility elsewhere |
| The Bink layer | `LyN/Bink/Ffmpeg.cmake` | FFmpeg 9.0.2 built per OS: dylibs on macOS, `.so.63` on Linux, DLLs with import libraries for mingw-w64 (cross or MSYS2) |
| Reading the archives | `LyN/BigFile/Archive.*` | Windows reads with `CreateFileW` and `ReadFile` at an offset (the `pread` of the other systems); the POSIX path is unchanged |
| The shader chain | `Host/Platform/Sdl/NoShaderChain.cmake` | an empty placeholder per shader library, so the build and the manifest work until the Vulkan chain (SPIR-V) exists |
| The renderer, for now | `Host/Tools/NullRenderer/` | `Host::Render::Renderer` with every call accepted and nothing drawn, so the program links and runs; `-DZD_NULL_RENDERER=OFF` leaves the renderer to a backend |
| Packaging | `Host/Platform/Windows.cmake`, `Linux.cmake`, `Host/Platform/Sdl/SdlPlatform.cmake` | `build/app/` holds the program, the gamecode library, FFmpeg's libraries and `resources/`; `ninja zombi_data` links the game's Data into it (a symbolic link, a junction on Windows) |
| The Windows manifest | `Host/Platform/Windows/ZOMBI.manifest`, `ZOMBI.rc` | UTF-8 as the active code page, paths longer than 260 characters, per-monitor DPI |

The structure follows the platform layout notes: `Platform/Windows/` and `Platform/Linux/` carry the same file
names as `Platform/MacOS/` where the job is the same, and `Windows.cmake` and `Linux.cmake` stand beside `MacOS.cmake`, picked by
`if(WIN32)` and `elseif(UNIX)` after `if(APPLE)`. What Windows and Linux share is `Platform/Sdl/`, not copied twice; macOS shares
`SdlInput.cpp` and `SdlFatalBox.cpp` with them and keeps its own window (Cocoa and Metal).

## 2. Every Apple-specific assumption that was found, and what became of it

| Assumption | Where | Now |
|---|---|---|
| `dlopen`, `dlsym`, `dlerror`, `dladdr` | `LyN/AiNative/LibraryLoading.cpp` | `DynamicLibrary.h` (the macOS calls are the same, inline) |
| `librabbids.dylib`, the bundle's `Contents/Frameworks` | `LibraryLoading.*`, `Host/Tools/Play/PlayerSession.cpp` | `GAMECODE_LIBRARY_FILE`; the library sits beside the executable on Windows and Linux (`$ORIGIN` run path as DT_RPATH, so FFmpeg's libraries find each other there) |
| `@rpath`, `@executable_path`, `-framework`, `.app`, `Contents/` | `MacOS.cmake`, `Ffmpeg.cmake`, `CMakeLists.txt` | macOS only, unchanged; the other OSes' files name none |
| `~/Library/Application Support/zdecomp`, `~/Library/Logs/ZOMBI` | `Platform/MacOS/Folders.cpp`, `LyN/SaveGame/SaveImplementation.cpp`, `Gear/Logging` | the macOS paths stay behind `__APPLE__`; the others use `Gear::userDataFolder()` and `logFolder()` |
| `pthread_main_np()` | `Gear/Logging/FatalBox.cpp` | `Gear::isMainThread()` |
| execinfo's `backtrace` | `Gear/Logging/Log.cpp` | guarded; Windows gets a `CaptureStackBackTrace` form (`Gear::backtraceLines`) |
| `localtime_r`, `setenv`, `mkdtemp` | `Gear/Logging`, `Rabbids/Save`, `Rabbids/Library/MsvcRuntime.cpp` | `Gear::localTimeOf`, `setEnvironment`, `makeTempFolder` (inline POSIX wrappers: the macOS object code is the same) |
| `pread` on a file descriptor | `LyN/BigFile/Archive.cpp` | a Windows branch |
| `<malloc/malloc.h>`, malloc zones | `Host/App/Bench.cpp` | guarded; the three heap numbers read 0 elsewhere |
| CommonCrypto SHA-256 | `Host/DataPack/Hashing.cpp` | already had a portable one behind `__APPLE__` |
| `__attribute__((visibility))` exports, `libstdc++` includes | `Rabbids/Library`, `Rabbids/Inspection`, six files | `ABI_LIBRARY_EXPORT`; `<algorithm>` and `<cmath>` added where libc++ gave them transitively |
| `fork`, `pipe`, `waitpid` in the `zd_dump` checks | `Host/Tools/Dump` | `PosixShim.h` gives Windows `pipe`, `setenv`, `unsetenv`; the two checks that fork a child (`AssertCheck`, `LogSinksCheck`) are compiled out on Windows and say so |
| `ZOMBI.app/Contents/MacOS/ZOMBI` in `tools/*.py` | 68 lines | not changed: every script reads `ZD_ZOMBI` (and `ZD_DATA`); set them to `app/ZOMBI` or `app/ZOMBI.exe`. `tools/regress.sh` and the fingerprint tools are macOS developer scripts |
| The Homebrew codecs of `zd_pack` | `Pack.cmake` | not built for Windows or in a cross build (it reads and writes with `pread` and `pwrite` and finds the build machine's libraries); a native Linux build builds it when pkg-config finds the codecs |

Not changed on purpose: `Host/Tools/VulkanSpike` (the Vulkan agent's) and `Host/Render/`. `Platform.h` got one comment fixed, after the seams merged (the fatal box is `Platform/Sdl/SdlFatalBox.cpp`).

## 3. The hand-offs to the renderer backend

The Vulkan backend ([vulkan-backend.md](vulkan-backend.md), 3.9 and 3.10) needs two things from the platform layer. Both are interfaces the backend
fills in, so the platform layer needs no change when it lands:

**The window.** `Host/Platform/Sdl/SdlWindow.h` declares `Host::Platform::Sdl::Presenter`: `windowFlags()` (`SDL_WINDOW_VULKAN`),
`attach(window, vsync, framebufferOnly)` (the surface and the swapchain), `acquire()`, `drawFrame(...)` and `renderAndPresent(...)` (the render
thread's present and the loop's; both hand the handler or the callback a `Platform::FrameTarget`: the command buffer and the acquired image's
pass as `Render::CommandBufferHandle` and `RenderPassHandle`, the `PixelFormat`, the size and the clear colour), `surfaceSize`, `setVsync`, `detach`,
and `createDevice()`, which returns the `Render::DeviceHandle` that `Platform::createGraphicsDevice` returns and `Renderer(DeviceHandle, shaderDir)`
takes. These are the shapes of the Vulkan seams that merged on 2026-12-07 (V1, `Render/GpuHandle.h`, `PixelFormat.h`, `Backend.h`); the first version of
this layer was written against the earlier `void*` ones and was adapted to them. The backend calls `Sdl::setPresenter(&it)` once before `Platform::run`. With no presenter
the window opens, reads its input, updates the game every frame and draws nothing.

**The text.** `Host/Overlay/TextBatch.h`: the FreeType renderer builds the quads and the atlas on the CPU and, at `draw`, calls the
function the backend registered with `setTextDrawFunction(...)` with the `CommandBufferHandle` and `TextureHandle` it was given (the overlay callback's, `Renderer::Overlay`) and a `TextBatch`: the vertices (20 bytes: position, uv, colour; the layout of
`zd/overlay/text.hlsl`'s `vs_Text`), the atlas as RGBA8 (every channel holds the coverage; the cell at the top left is solid, which
the rectangles sample), and a stable `atlasId` with an `atlasVersion` that changes when the atlas does, so the backend uploads once. The backend only draws
textured quads over the finished frame. The atlas and its layout are the CoreText ones' (32 columns, a cell is the advance wide and
`ceil(ascent + descent) + 1` high, the line is a cell and `round(font * 0.15)`), so a screen of text lines up the same way.

**Camera.** `Host::Render::Camera`'s four functions (`forward`, `right`, `view`, `projection`) are defined in `Render/Metal/Renderer.mm`.
`NullRenderer.cpp` carries the same code, line for line, so the program links without that file; a backend that does not link
`NullRenderer.cpp` has to carry them, and the two copies go to one file when the seam is cleaned.

## 4. How it was built here, with what result

Everything below ran on the development Mac (macOS 27, Apple silicon) on 2026-12-07, in build folders of the worktree (`engine/build-win`, `engine/build-linux`,
`engine/build-mac`, all git-ignored).

### 4.1 Windows (mingw-w64 GCC 16.2, UCRT, x86-64)

```
brew install mingw-w64
export PATH=/opt/homebrew/bin:$PATH
cmake -S engine -B engine/build-win -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/engine/cmake/mingw-w64-x86_64.cmake
ninja -C engine/build-win
```

**Result: the whole build compiles and links, with no error.** `app/` holds `ZOMBI.exe` (the manifest embedded), `rabbids.dll` (it exports exactly
`rabbids_Library_start`, `rabbids_Log_attach` and `rabbidsToolsGet`), FFmpeg's three DLLs (built from the pinned 9.0.2 source by the
cross compiler) and the tools (`zd_dump.exe`, `zd_scene.exe`, ...). `ZOMBI.exe` imports only Windows system DLLs, FFmpeg's and the UCRT: libgcc, libstdc++ and winpthreads are linked
in statically. SDL3 builds with WASAPI, DirectSound, XInput, RawInput, HIDAPI and the Windows window driver.

**FFmpeg's DLLs and winpthreads.** The first package failed to start under Wine (CrossOver, on the development Mac): exit 53 and nothing printed, even for `--list-switches`. `avutil-61.dll` imported
`libwinpthread-1.dll` (the GCC runtime that mingw's GCC links in; FFmpeg's own threads are Windows threads) and the zip did not hold it; a real Windows PC would have shown "libwinpthread-1.dll was not found".
The fix is at the root: `LyN/Bink/Ffmpeg.cmake` configures FFmpeg with `--extra-ldflags="-static-libgcc -static"`, the flags the program and `rabbids.dll` already had (`engine/cmake/mingw-w64-x86_64.cmake`), so no DLL of the package imports
winpthreads any more. **Wine's exit 53 means a DLL the program imports was not found** (the loader fails before any code of ours runs, and the CrossOver wrapper prints nothing); on Windows it is the box "<name>.dll was not found".
`tools/package_windows.sh` now refuses to ship such a package (section 5.0).

Never done: running any of it on Windows (the package has been started under Wine, section 5.0).

**Windows on ARM64 (not built).** A Windows on ARM machine or virtual machine runs the x64 `ZOMBI.exe` through its own emulation, which is the way to
try it first. A native ARM64 build would be `aarch64-w64-mingw32` from [llvm-mingw](https://github.com/mstorsjo/llvm-mingw/releases) (a tarball that runs on
macOS; Homebrew has no formula for it, so it is not fetched here). It needs a toolchain file beside `mingw-w64-x86_64.cmake` that names that compiler, and
`--arch=aarch64` in the FFmpeg configure of `LyN/Bink/Ffmpeg.cmake`; nothing of that is written, so it is not claimed. The command, once both exist:
`cmake -S engine -B engine/build-win-arm64 -G Ninja -DCMAKE_TOOLCHAIN_FILE=$PWD/engine/cmake/llvm-mingw-aarch64.cmake && ninja -C engine/build-win-arm64`. [I]

### 4.2 Linux (clang 23 and lld, glibc 2.36, x86-64)

```
brew install llvm lld xz
tools/linux_cross_sysroot.sh engine/build-linux-sysroot
cmake -S engine -B engine/build-linux -G Ninja -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_TOOLCHAIN_FILE=$PWD/engine/cmake/linux-clang-x86_64.cmake \
      -DZD_LINUX_SYSROOT=$PWD/engine/build-linux-sysroot -DSDL_UNIX_CONSOLE_BUILD=ON
ninja -C engine/build-linux
```

`tools/linux_cross_sysroot.sh` downloads nine Debian 12 packages (glibc and its headers, the kernel headers, libstdc++ 12 and libgcc, libcrypt: 12 MB) from
`deb.debian.org`, checks each one's SHA-256 against the value written in the script, unpacks only headers and libraries, and makes the packages'
absolute symbolic links relative. It runs nothing from them.

**Result: the whole build compiles and links, with no error**, including FFmpeg's three `.so` files (cross-built with clang). `app/` holds `ZOMBI`, `librabbids.so` (exports the same
three functions; DT_RPATH `$ORIGIN`) and the tools. `-DSDL_UNIX_CONSOLE_BUILD=ON` is only for this cross build: the sysroot has no X11 or Wayland headers, so SDL
is built without a video driver. A tester's own Linux (section 5.2) has them and omits the option.

Never done: running any of it; SDL's X11, Wayland, PipeWire, PulseAudio, ALSA and dialog code paths were not compiled (the sysroot has none of those headers), and
neither were Debian's own X and Wayland libraries linked: those are what a tester's `apt` supplies.

### 4.3 macOS (the build that must not change)

See section 7.

### 4.4 The FreeType text renderer, run natively

The renderer was also compiled and run on the development Mac (a harness of a few lines, outside the repository, against Homebrew's FreeType 2.14.3 and the embedded
font): it builds the 320 x 140 atlas, measures the font (a 10-pixel advance at 16 pixels, a 22-pixel line), lays out
a line with arrows, Greek letters, a triangle, the full block and a Latin-1 character, and emits the quad list and one atlas that the harness
dumped and looked at. That checks the renderer's logic and the font's coverage; it does not check FreeType 2.14.1 built by our CMake, nor the backend's use of the atlas.

## 5. The checklist for the tester

### 5.0 The zip for a person who only runs it (Windows)

`tools/package_windows.sh` (run on the Mac after `ninja -C engine/build-win`) writes `out/windows-package/ZOMBI-<commit>-windows-x64.zip`:
`ZOMBI.exe` and `rabbids.dll` and FFmpeg's three DLLs (all stripped of debug information: 600 MB of it otherwise), the `resources/` folder of shader
placeholders, `THIRD_PARTY_NOTICES.md` and `<zip>/README-WINDOWS.txt`. **No game data, and no tool** (the script stops if a `Data` folder, a `.bfz`, a `.big`
or a `.bik` is in what it packs). libgcc, libstdc++ and winpthreads are linked into `ZOMBI.exe`; it imports Windows' own DLLs, the Universal C Runtime (part of Windows
10 and 11) and FFmpeg's, so nothing is installed. The zip is never committed.

**The two checks of `tools/package_windows.sh`**, which stop the packaging when they fail (so a package with a missing dependency cannot be made):

1. **Imports.** `x86_64-w64-mingw32-objdump -p` reads the import table of every `.exe` and `.dll` in the package; each imported DLL must be on the script's short allow-list of Windows' own DLLs (`kernel32`, `user32`, `gdi32`, `advapi32`, `shell32`,
   `ole32`, `oleaut32`, `winmm`, `imm32`, `setupapi`, `version`, `bcrypt`, `ws2_32` and `api-ms-win-crt-*`, the Universal C Runtime's API sets: what the program, `rabbids.dll` and FFmpeg import today) or be in the package. A new name stops the script; it is
   looked at before it is added. On the first build this check printed `avutil-61.dll imports libwinpthread-1.dll, which is neither a Windows DLL on the allow-list nor in the package` and nothing else: the bug above.
2. **Wine smoke**, only when CrossOver's `wine` exists (`/Applications/CrossOver.app/Contents/SharedSupport/CrossOver/bin/wine`, the bottle `Gaming`; `--wine PROGRAM`, `--bottle NAME`, `--no-wine`; otherwise it says it was skipped). The script unpacks the zip in
   a temporary folder, with `ZD_SAVE_DIR` and `ZD_CONFIG_DIR` in it, and runs (a) `ZOMBI.exe --list-switches`: exit 0 and the switch table on standard output (this also proves the GUI-subsystem exe prints on the terminal that started it, section 6.13);
   (b) `ZOMBI.exe` with no Data and no `--data`, with Wine's display driver off (`WINEDLLOVERRIDES=winemac.drv=`) so that no window opens on the Mac, killed by its process id after 20 seconds: it must not die while loading (exit 53 or a
   loader message). Both are started and killed by the script, which also stops any wine server it started, by id. **What this can see and what it cannot:** it proves the files are enough to load and to run the command line, and that the
   start-up with no Data does not crash at once; it cannot see the "There is no BigFile to load." box (a message box needs a display, and none is open), nor anything of the game, nor Windows' loader (Wine's is a re-implementation).

`<zip>/README-WINDOWS.txt` is four lines, the build's commit in the first:

```
ZOMBI <commit>
To play: put the "Data" folder from your legally obtained copy of the game into the same folder as this file and the exe, then run the exe.

If you get a SmartScreen warning, ignore it; this isn't malicious.

Logs are written to %APPDATA%\zdecomp\logs.
```

What lies behind those lines, for whoever helps him:

- **Where the program looks for Data** (`Host/App/DataFolder.cpp`, in this order): `--data <folder>`; `resources\Data` beside the exe; **`Data` beside the exe** (the README's
  way); the folder chosen in an earlier run (`%APPDATA%\zdecomp\data_folder.txt`); and last, with no option given, a window that asks for the folder and remembers the choice. A folder counts when it
  holds at least one `.bfz` archive. In Steam the folder is: right-click the game, Manage, Browse local files; the `Data` folder is in it. It is 21 GB: a copy is not needed,
  a junction is enough (`mklink /J Data "<the Steam folder>\Data"` in a command prompt run in the folder with the exe) or the window that asks.
- **If there is no Data**: the start-up box (title "Startup error") says "There is no BigFile to load.", the folders it looked in and what to do, and the log file has the same
  text; with `--data <folder that is not there>` the box is the exe's "Could not open BigFile <folder>". `Host/App/DataFolder.cpp: dataSearchReport` makes the first text, only on
  Windows and Linux (deviations 22 and T660: the macOS box keeps the exe's words alone). Nothing about this can be silent: the box is `SDL_ShowSimpleMessageBox`, shown before the window exists.
- **The log files** are `%APPDATA%\zdecomp\logs\ZOMBI-<date>-<time>.log` (the ten newest are kept). To send one back: open `%APPDATA%\zdecomp\logs` (type that in the Explorer's address bar),
  select the newest `.log`, right-click, Send to, Compressed (zipped) folder.
- **The saves and the settings** are in `%APPDATA%\zdecomp`. No console window opens beside the game: `ZOMBI.exe` is a GUI-subsystem program (section 6.13). Started from a terminal it prints there (`--list-switches`, `--headless`, the log lines); note that `cmd` does not wait for a GUI program, so for the tool modes use `start /wait ZOMBI.exe --list-switches` or redirect the output.
- **SmartScreen** says "Windows protected your PC" because the exe is not signed (no certificate): More info, then Run anyway. **An antivirus** may quarantine a new unsigned program that loads a DLL (`rabbids.dll`) and
  reads a 21 GB folder; if the exe or the DLL disappears from the folder, restore it from the quarantine and add the folder as an exception. [I] nobody has seen either.
- **What to try and report**, in this order, stopping where it stops: it starts (a window opens, even with no picture: the renderer is the null one until the Vulkan backend lands); the log file exists; the menu or the first screen
  is reached; a new game starts; five minutes of play; full screen on and off; the window resized; sound; a pad if there is one; quitting by the window's close button. For each: passed, or the text of the box
  and the log file.
- **For the maintainer's own run in a virtual machine**: the same zip. To keep the machine's real files out of the way, start `ZOMBI.exe` from a command prompt with `set ZD_SAVE_DIR=C:\zd-test\save` and
  `set ZD_CONFIG_DIR=C:\zd-test\config` first, and `ZOMBI.exe --data "\\Mac\...\Data"` (or the shared folder's path as the virtual machine shows it) so the 21 GB are not copied. The log files go to `%APPDATA%\zdecomp\logs` of the
  virtual machine's user. In a Windows on ARM virtual machine the x64 exe runs under emulation (Windows 11 on ARM has the x64 emulation; use that, not Windows 10 on ARM). [I]

Send back: which steps passed, the exact text of the first error, and the log lines a step asks for. A step that
fails stops the list there; say where.

### 5.1 Windows (10 or 11, x86-64)

1. **Install** MSYS2 (msys2.org), open the **UCRT64** shell and run
   `pacman -S --needed mingw-w64-ucrt-x86_64-gcc mingw-w64-ucrt-x86_64-cmake mingw-w64-ucrt-x86_64-ninja mingw-w64-ucrt-x86_64-nasm make diffutils git curl xz`.
   (MSVC is not supported: the code uses GCC and clang extensions and its numbers are checked on those compilers.) [I]
2. **Build**, in the UCRT64 shell, from the repository's root:
   `cmake -S engine -B engine/build-win -G Ninja && ninja -C engine/build-win`
   The first build fetches SDL3, FreeType, DejaVu and FFmpeg (a few hundred MB, needs the network) and takes a while.
   Report any compile or link error. (The first build is where a native MSYS2 build differs from this cross build: FFmpeg's `configure` needs the MSYS2 `make` and a native
   `gcc`.)
3. **Data**: copy or point at the game's `Data` folder (it is not in the repository). Either `ninja -C engine/build-win zombi_data` after
   `cmake ... -DZD_DATA_SOURCE=C:/path/to/Data` (makes a junction; nothing is copied), or run with `--data C:\path\to\Data`.
4. **Start**: `engine\build-win\app\ZOMBI.exe --data C:\path\to\Data`. Expected today: **a window with no picture** (the renderer is the null one), the game clock
   running, the boot sound if the audio works. Report: does a window open, its title and size, does it close on its close button. (No console window opens; the log lines of
   start-up are in the log file, and in the terminal if `ZOMBI.exe` was started from one.)
5. **Audio**: is there sound from the boot logos? Which device? (`[Sound]ERR6000`, `6001` or `6017` in the log are the audio failures.)
6. **Input**: with the window focused, does the log show the keys and a plugged-in pad? Rumble, if the pad has it.
7. **Folders**: after one run, do these exist: `%APPDATA%\zdecomp` (saves, config) and `%APPDATA%\zdecomp\logs` (a log file)? Set `ZD_SAVE_DIR` and `ZD_CONFIG_DIR`
   to temporary folders first if there is a real save you care about (the game writes there).
8. **The picker**: start without `--data` and without a Data folder beside `ZOMBI.exe`: a "choose a folder" dialog should appear.
9. **A fatal box**: `ZOMBI.exe --data C:\nonexistent` should show a "Startup error" box with the text, then end.
10. **Headless**: `ZOMBI.exe --headless ...` (see [engine.md](../engine.md)) runs without a window: the checks that do not need a picture are the place the game's numbers can be compared with the macOS ones (section 6, the libm).

### 5.2 Linux (x86-64, glibc 2.36 or newer; Ubuntu 22.04 or later, Debian 12, Fedora, Arch)

1. **Install** (Debian or Ubuntu names; the SDL3 build dependencies of
   [SDL's Linux README](https://wiki.libsdl.org/SDL3/README-linux)):
   `sudo apt install build-essential clang cmake ninja-build pkg-config nasm curl xz-utils git libasound2-dev libpulse-dev libpipewire-0.3-dev libudev-dev libdbus-1-dev libx11-dev libxext-dev libxcursor-dev libxi-dev libxrandr-dev libxfixes-dev libxss-dev libxkbcommon-dev libwayland-dev libdrm-dev libgbm-dev libvulkan-dev`
   (`zenity` or `kdialog`, or the desktop portal, serve the folder picker.)
2. **Build**: `cmake -S engine -B engine/build-linux -G Ninja && ninja -C engine/build-linux` (add `-DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_COMPILER=clang`
   to build with clang, the compiler this was cross-built with; GCC is untried). [I] Report any compile or link error.
3. **Data** and **start**: `ninja -C engine/build-linux zombi_data` (a symbolic link, with `-DZD_DATA_SOURCE=/path/to/Data`) or `--data /path/to/Data`;
   `engine/build-linux/app/ZOMBI --data /path/to/Data`. Expected today: a window (X11 or Wayland) with no picture.
4. As 5.1 steps 4 to 10: window, audio (which driver SDL chose: set `SDL_AUDIO_DRIVER` to try another), input, `~/.local/share/zdecomp` and `~/.local/state/zdecomp/logs`,
   the folder picker, the fatal box, headless.
5. **Whether `librabbids.so` loads**: the log says `can't load` with `dlerror`'s text if the run path or a library is wrong; report that line.

### 5.3 For both

When the picture exists (the Vulkan backend), the first check is the same scene as the macOS render, compared by
`tools/regress.sh --renders`'s method; that is the backend's document, not this one.

## 6. What nobody has checked [I]

Each of these is an assumption of ours, not a trace of the original, and is in [deviations.md](../deviations.md) (Temporary, T-row for this port).

1. **No run, anywhere.** Not one of the new files has executed. Compiling proves the names and types, not the behaviour.
2. **The game's numbers on other compilers and libms.** The engine's arithmetic is bit-checked against the exe on macOS with clang. GCC (mingw) ignores
   `#pragma clang fp contract(off)`; the build never passes `-march=native` or `-ffast-math`, so no fused multiply-add is generated for the default x86-64 target, but
   `sin`, `cos`, `pow`, `exp`, `atan2` come from the Windows UCRT or glibc, which may differ in the last bit from macOS's libm
   (deviations 6 and 9 say the engine has its own for the ones the exe imports). The first headless check on a Windows or Linux machine that compares a run
   with the macOS golden output will say.
3. **The window**: the loop is `App.mm`'s transliterated; the SDL3 calls (full-screen, display modes, the mouse capture, the text input, the display refresh) behave as documented but were not seen.
4. **Audio**: the stream's callback size, the device's rate conversion and the underrun behaviour; the failure codes (`6000`, `6001`, `6017`) are our mapping [I] as on macOS.
5. **The folders**: the paths the Known Folder API returns on a given Windows, the XDG variables on a given distribution; `%APPDATA%` is Roaming (the saves would follow a roaming profile).
6. **The reads of the archives on Windows**: `ReadFile` with an `OVERLAPPED` offset on a handle opened without `FILE_FLAG_OVERLAPPED`, in pieces of at most 1 GiB (the 21 GB game's biggest archives): the offset form is the documented way to do `pread` on Windows.
7. **FFmpeg**: configure flags for mingw (`--target-os=mingw32`) and Linux cross builds (`--target-os=linux`); built without assembly when `nasm` is absent (the development Mac has none): slower Bink decoding, same output. The DLL and
   `.so` names (`avformat-63.dll`, `libavformat.so.63`) are the pinned release's major versions.
8. **Run paths**: DT_RPATH (`--disable-new-dtags`) rather than DT_RUNPATH so that FFmpeg's libraries find each other beside the program; on Windows the DLLs beside the executable.
9. **DejaVu's glyphs** are not Menlo's: the overlay text looks different (same cell size, same layout, a different face). The atlas holds the same characters; that every one has a glyph was checked (4.4).
10. **FreeType's rendering**: the atlas is rasterised with `FT_LOAD_TARGET_NORMAL` (anti-aliased) or, for the status overlay's `crisp` text, `FT_LOAD_TARGET_MONO` (the hinted outline, hard pixels); how either looks was seen as an image from the harness on the development Mac only.
11. **`SDL_UNIX_CONSOLE_BUILD`** was used for the cross build only; a normal Linux build uses the real video drivers.
12. **Thread names, main-thread test and the stack walk** (`Gear/Core/Portable.cpp`): `isMainThread` on Windows is "the thread that ran static initialisation"; the Windows backtrace is `CaptureStackBackTrace` without symbols.
13. **The GUI subsystem on Windows**: `ZOMBI.exe` is built with `-mwindows` (`WIN32_EXECUTABLE` in `Platform/Windows.cmake`), so no console window opens beside the game, and `main` starts with `Host::Platform::attachParentConsole` (`Platform/Windows/Console.cpp`: `AttachConsole(ATTACH_PARENT_PROCESS)`, and `CONOUT$` or `CONIN$` for each of standard input, output and error that the process was started without; a redirected stream keeps its own). The log file is written as before. Seen under Wine only (`--list-switches` prints on the terminal, exit 0); on Windows itself nobody has seen it, and `cmd` returns to its prompt before a GUI program ends, so the text of a tool mode may appear after the prompt (`start /wait`, or a redirect, avoids that). The tools (`zd_dump.exe`...) keep the console subsystem. [I]
14. **No code signing, installer or icon** for Windows; no `.desktop` file or icon for Linux. The icon is `engine/assets/appIcon.png`.
15. **Big-endian, 32-bit, Linux on ARM and a native Windows on ARM build**: nothing was considered; the targets are x86-64 only (Windows on ARM runs the x64 build by emulation, [I]; the native build is in 4.1, not made).
16. **The `Presenter` and `TextBatch` interfaces**: designed from [vulkan-backend.md](vulkan-backend.md) 3.9, 3.10 and 7 (V5, V7) before the backend exists, and adapted to the merged V1 seams (`DeviceHandle`, `FrameTarget`, `CommandBufferHandle`, `TextureHandle`, `PixelFormat`); they compile against them, nothing draws through them; the backend's author may change them.
17. **The package**: the zip was made on the development Mac and never opened on Windows; `strip --strip-unneeded` on the PE files, the zip's layout, the README's CRLF lines, and everything in 5.0 about SmartScreen and an antivirus are assumptions. The first-run box (no Data folder) is compiled, not seen.
18. **Linux, by decision**: never run by anyone and not to be, for now: the maintainer has no Linux machine, so section 5.2 is for a third person who may never come.

## 7. The macOS build is unchanged

Checked on 2026-12-07 twice: first on the code written against the old interfaces, then again after `enhancements` (Vulkan V1 `52c7ebc1e` and V4a) was merged into the branch and the layer was adapted to it. The last check is against a build of `enhancements` itself (`git archive enhancements` built in another folder):

- `tools/cleanup_fingerprint.py`, before and after: 657 objects, 32007 functions before and after. 654 objects are identical (`Viewer.cpp`, `DataFolder.cpp`, `Platform.h`'s users, `LibraryLoading.cpp`, `PlayerSession.cpp`, `Archive.cpp`, `Log.cpp` among them). Three zd_dump objects differ and only by the build folder's name: `Dump.cpp` (identical when its assembly is compared), `AssertCheck.cpp` and `LogSinksCheck.cpp` (`tools/cleanup_asm_compare.py`: the assembly differs in the string of `__FILE__` and in its length, 107 against 121 characters, and nowhere else).
- `ZD_BIN=engine/build-mac tools/regress.sh` (everything: the texts and the renders, since V1 changed what the renderer reads) against the baselines of a build of `enhancements`: 963 cases, 962 identical; `door_async_load` differed (asynchronous loading order, the known noise: the start commit's own build differs the same way against its own baseline) and is identical when run alone.
- Every edit that is not an `#ifdef`, a new file or a CMake branch is an inline wrapper over the POSIX call it replaced (always inline, the signature of the call), or a moved declaration. The start-up box that names the folders searched (5.0) is `#ifndef __APPLE__`, so the macOS box and its code are the exe's.
- `tools/cleanup_names.py validate` (0 errors; 88 warnings, 82 of them there before), `tools/check_doc_paths.py --baseline docs/after-finishing/doc-paths-baseline.txt` (no new miss) and `tools/format.sh --check` pass.
- The Windows and Linux cross builds were run again after the merge and after the last edit (4.1 and 4.2): `ninja` exits 0 for both.

## 8. Where each piece is

```
engine/cmake/mingw-w64-x86_64.cmake            the Windows cross toolchain
engine/cmake/linux-clang-x86_64.cmake          the Linux cross toolchain (needs the sysroot)
tools/linux_cross_sysroot.sh                   the pinned Debian sysroot
tools/package_windows.sh                       the zip for a person who only runs it (5.0)
engine/src/Host/Platform/Windows.cmake, Linux.cmake, Sdl/SdlPlatform.cmake
engine/src/Host/Platform/Windows/              Folders, BenchStats, Console (the GUI-subsystem exe's terminal), ZOMBI.rc, ZOMBI.manifest
engine/src/Host/Platform/Linux/                Folders, BenchStats
engine/src/Host/Platform/Sdl/                  SdlWindow, SdlApp, SdlAudio, SdlFolderDialog, SdlFatalBox, NoShaderChain.cmake, LinkData.cmake
engine/src/Host/Overlay/FreeType/              TextRenderer.cpp, FreeType.cmake, EmbedFont.cmake, FontData.h
engine/src/Host/Overlay/TextBatch.h, TextCharacters.h
engine/src/Host/Tools/NullRenderer/            the renderer without a picture
engine/src/Host/Tools/Dump/PosixShim.h
engine/src/Gear/Core/Portable.h, Portable.cpp
engine/src/LyN/AiNative/DynamicLibrary.h
```

The third-party code this adds, fetched at build time and never committed: SDL3 (already), FreeType 2.14.1 (the FreeType License), DejaVu Sans Mono 2.37 (Bitstream Vera licence and public-domain changes), Vulkan-Headers (the backend's), and, for the Linux cross build only, nine Debian 12 packages (headers and libraries, GPL-compatible
licences; nothing of them is shipped). [THIRD_PARTY_NOTICES.md](../../THIRD_PARTY_NOTICES.md) has the notices.
