# The Windows and Linux ports: the platform layer (2026-12-07)

> **Status 2026-12-07.** The platform layer of the Windows and Linux ports is written and **compiled**, and **never run**: this
> Mac has neither a Windows nor a Linux machine, so nothing here has been started once. The portable engine, the gamecode
> library, the host and every tool compile and link for Windows (mingw-w64, from this Mac) and for Linux (clang and lld against
> a Debian 12 sysroot, from this Mac). The program opens a window without a picture until a renderer backend is wired in (the
> Vulkan one, [vulkan-backend.md](vulkan-backend.md)); section 5 is the checklist for the person who has the machines, section 6 is
> every assumption nobody could check.
> Nothing in the game's behaviour changed: the macOS build is the one it was (section 7).

## 1. What was done

| Job | Where | What it is |
|---|---|---|
| Folders | `Host/Platform/Windows/Folders.cpp`, `Host/Platform/Linux/Folders.cpp`, `Gear/Core/Portable.*` | Windows: the Known Folders (`SHGetKnownFolderPath`: `RoamingAppData`\zdecomp for saves and config, `LocalAppData`\zdecomp\logs), `GetModuleFileNameW` for the program's folder. Linux: `$XDG_DATA_HOME` or `~/.local/share` + `zdecomp`, `$XDG_STATE_HOME` or `~/.local/state` + `zdecomp/logs`, `/proc/self/exe` |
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

The structure follows [wave6-platform-layout.md](wave6-platform-layout.md): `Platform/Windows/` and `Platform/Linux/` carry the same file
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

Not changed on purpose: `Host/Tools/VulkanSpike` (the Vulkan agent's) and `Host/Render/` and `Platform.h` (a parallel change).

## 3. The hand-offs to the renderer backend

The Vulkan backend ([vulkan-backend.md](vulkan-backend.md), 3.9 and 3.10) needs two things from the platform layer. Both are interfaces the backend
fills in, so the platform layer needs no change when it lands:

**The window.** `Host/Platform/Sdl/SdlWindow.h` declares `Host::Platform::Sdl::Presenter`: `windowFlags()` (`SDL_WINDOW_VULKAN`),
`attach(window, vsync, framebufferOnly)` (the surface and the swapchain), `acquire()`, `drawFrame(...)` and `renderAndPresent(...)` (the render
thread's present and the loop's), `surfaceSize`, `setVsync`, `detach`, and `createDevice()` for `Platform::createMetalDevice`
(whose name is the seam agent's to change). The backend calls `Sdl::setPresenter(&it)` once before `Platform::run`. With no presenter
the window opens, reads its input, updates the game every frame and draws nothing.

**The text.** `Host/Overlay/TextBatch.h`: the FreeType renderer builds the quads and the atlas on the CPU and, at `draw`, calls the
function the backend registered with `setTextDrawFunction(...)` with a `TextBatch`: the vertices (20 bytes: position, uv, colour; the layout of
`zd/overlay/text.hlsl`'s `vs_Text`), the atlas as RGBA8 (every channel holds the coverage; the cell at the top left is solid, which
the rectangles sample), and a stable `atlasId` with an `atlasVersion` that changes when the atlas does, so the backend uploads once. The backend only draws
textured quads over the finished frame. The atlas and its layout are the CoreText ones' (32 columns, a cell is the advance wide and
`ceil(ascent + descent) + 1` high, the line is a cell and `round(font * 0.15)`), so a screen of text lines up the same way.

**Camera.** `Host::Render::Camera`'s four functions (`forward`, `right`, `view`, `projection`) are defined in `Render/Metal/Renderer.mm`.
`NullRenderer.cpp` carries the same code, line for line, so the program links without that file; a backend that does not link
`NullRenderer.cpp` has to carry them, and the two copies go to one file when the seam is cleaned.

## 4. How it was built here, with what result

Everything below ran on this Mac (macOS 27, Apple silicon) on 2026-12-07, in build folders of the worktree (`engine/build-win`, `engine/build-linux`,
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

Never done: running any of it (there is no Wine here either).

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

The renderer was also compiled and run on this Mac (a harness of a few lines, outside the repository, against Homebrew's FreeType 2.14.3 and the embedded
font): it builds the 320 x 140 atlas, measures the font (a 10-pixel advance at 16 pixels, a 22-pixel line), lays out
a line with arrows, Greek letters, a triangle, the full block and a Latin-1 character, and emits the quad list and one atlas that the harness
dumped and looked at. That checks the renderer's logic and the font's coverage; it does not check FreeType 2.14.1 built by our CMake, nor the backend's use of the atlas.

## 5. The checklist for the tester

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
   running, the boot sound if the audio works. Report: does a window open, its title and size, does it close on its close button, does the
   console show the log lines of start-up.
5. **Audio**: is there sound from the boot logos? Which device? (`[Sound]ERR6000`, `6001` or `6017` in the log are the audio failures.)
6. **Input**: with the window focused, does the log show the keys and a plugged-in pad? Rumble, if the pad has it.
7. **Folders**: after one run, do these exist: `%APPDATA%\zdecomp` (saves, config) and `%LOCALAPPDATA%\zdecomp\logs` (a log file)? Set `ZD_SAVE_DIR` and `ZD_CONFIG_DIR`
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
7. **FFmpeg**: configure flags for mingw (`--target-os=mingw32`) and Linux cross builds (`--target-os=linux`); built without assembly when `nasm` is absent (this Mac has none): slower Bink decoding, same output. The DLL and
   `.so` names (`avformat-63.dll`, `libavformat.so.63`) are the pinned release's major versions.
8. **Run paths**: DT_RPATH (`--disable-new-dtags`) rather than DT_RUNPATH so that FFmpeg's libraries find each other beside the program; on Windows the DLLs beside the executable.
9. **DejaVu's glyphs** are not Menlo's: the overlay text looks different (same cell size, same layout, a different face). The atlas holds the same characters; that every one has a glyph was checked (4.4).
10. **FreeType's rendering**: the atlas is rasterised with `FT_LOAD_TARGET_NORMAL` (anti-aliased) or, for the status overlay's `crisp` text, `FT_LOAD_TARGET_MONO` (the hinted outline, hard pixels); how either looks was seen as an image from the harness on this Mac only.
11. **`SDL_UNIX_CONSOLE_BUILD`** was used for the cross build only; a normal Linux build uses the real video drivers.
12. **Thread names, main-thread test and the stack walk** (`Gear/Core/Portable.cpp`): `isMainThread` on Windows is "the thread that ran static initialisation"; the Windows backtrace is `CaptureStackBackTrace` without symbols.
13. **The console subsystem on Windows**: `ZOMBI.exe` opens a console window beside the game window. A GUI-subsystem build (`-mwindows`) is a one-line change once the tester has seen it run.
14. **No code signing, installer or icon** for Windows; no `.desktop` file or icon for Linux. The icon is the user's (`engine/assets/appIcon.png`, uncommitted).
15. **Big-endian, 32-bit and ARM Windows or Linux**: nothing was considered; the targets are x86-64 only.
16. **The `Presenter` and `TextBatch` interfaces**: designed from [vulkan-backend.md](vulkan-backend.md) 3.9, 3.10 and 7 (V5, V7) before the backend exists; the backend's author may change them.

## 7. The macOS build is unchanged

Checked on 2026-12-07, on the code of the last commits of the port, against a build of the commit the branch started from (`git archive HEAD` built in another folder):

- `tools/cleanup_fingerprint.py`, before and after: 656 objects, 32001 functions before and after. 653 objects are identical. Three zd_dump objects differ and only by the build folder's name: `Dump.cpp` (identical when its assembly is compared), `AssertCheck.cpp` and `LogSinksCheck.cpp` (the assembly differs in the string of `__FILE__` and in its length, 107 against 121 characters, and nowhere else). The other changed files that the macOS build compiles (`LibraryLoading.cpp`, `PlayerSession.cpp`, `Archive.cpp`, `Log.cpp`, ...) are identical.
- `ZD_BIN=engine/build-mac tools/regress.sh --texts` against the baselines of that start commit: 683 cases, 682 identical. `door_async_load` differs, and it differs the same way when the start commit's own build is run against its own baseline (asynchronous loading order: known noise), so it is not from the port.
- Every edit that is not an `#ifdef`, a new file or a CMake branch is an inline wrapper over the POSIX call it replaced (always inline, the signature of the call), or a moved declaration. `--renders` was not run: no code that the renderer reads was touched (`Host/Render` is untouched).
- `tools/cleanup_names.py validate` (0 errors, the 82 warnings were there before), `tools/check_doc_paths.py --baseline docs/after-finishing/doc-paths-baseline.txt` (no new miss) and `tools/format.sh --check` pass.

## 8. Where each piece is

```
engine/cmake/mingw-w64-x86_64.cmake            the Windows cross toolchain
engine/cmake/linux-clang-x86_64.cmake          the Linux cross toolchain (needs the sysroot)
tools/linux_cross_sysroot.sh                   the pinned Debian sysroot
engine/src/Host/Platform/Windows.cmake, Linux.cmake, Sdl/SdlPlatform.cmake
engine/src/Host/Platform/Windows/              Folders, BenchStats, ZOMBI.rc, ZOMBI.manifest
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
