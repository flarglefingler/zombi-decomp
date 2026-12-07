# Wave 6: lay the groundwork for more platforms (2026-11-17, the user's ask)

Along with the host's cleanup (tools split by command, `RendererImpl.h`, the app), wave 6 also sorts `engine/src/Host/` so that each operating system's code sits in its own folder and a new port is "add a folder", not "edit the shared code". This is groundwork only: no Windows or Linux code is written in wave 6, and nothing in the macOS build may change behaviour (regress identical).

## Target shape

```
Host/
  Platform/            what the host needs from an OS, portable code only (SDL3: window loop, keyboard, gamepad, audio)
    App.h Keyboard Gamepad Audio ...      the shared interface and the SDL3 parts that are not OS specific
    MacOS/             Objective-C++ and Cocoa/Metal-layer glue: App.mm's window-to-Metal-layer part, FolderDialog.mm, paths (save and config folders)
    (Windows/ Linux/   later: one folder each, the same file names, picked by CMake)
  Render/
    Renderer.h ...     the portable interface and everything that does not name a GPU API
    Metal/             the Metal backend (already its own folder: 31 .mm files)
    (D3D12/ Vulkan/ or SDL_GPU/   later, with the shader port)
  Overlay/ DebugFeatures/   the .mm parts move under the matching OS folder; the portable parts stay
  Tools/ App/               unchanged by this
```

## What wave 6 does for it

1. Survey every `.mm`, `<Metal/>`, `<Cocoa/>`, `<Foundation/>`, `__APPLE__` and `-framework` use under `Host/` (at the time of writing: 36 `.mm` files, 31 in `Render/Metal`, two in `Platform/Sdl`, two in `Overlay`, one in `DebugFeatures`) and put each in a table: portable, OS glue, or GPU backend.
2. Move the OS glue into `Platform/MacOS/` (and the overlay's and debug features' OS parts next to it), keep the shared headers free of Cocoa/Metal types; where a shared header names an `id<MTL...>` or similar, push it behind the Metal folder.
3. CMake: one `Host/Platform/<OS>.cmake` (sources, frameworks, link flags) chosen by `if(APPLE)`, so the portable list has no `-framework`.
4. Check how much of `Render/*.h` leaks Metal; list what a second backend would have to implement (the real interface), without writing one.
5. The save and config folder lookup (`~/Library/...`) behind one `Platform` function.
6. Docs: `Host/Platform/README.md` says what a new OS folder must provide; `docs/architecture.md` (wave 7) lists it.

Not in wave 6: the shader rewrite (HLSL with SDL_shadercross) and the second renderer. They come after the facelift, and the ports sit on them.

## 6a: the survey (2026-11-17) and what was done

The survey ran over every file under `Host/` (the tools too: `Host/Tools` has no `.mm`, no Apple include, no `__APPLE__` and no `~/Library` path; it is portable C++). Every `.mm` (36), `<Metal/...>`, `<AppKit/...>`, `<Cocoa/...>`, `<Foundation/...>`, `<QuartzCore/...>`, `<CoreText/...>`, `<CoreGraphics/...>`, `<ImageIO/...>`, `<CoreFoundation/...>`, `<AudioToolbox/...>`, mach, libproc, dyld and libmalloc include, every `-framework` and every `~/Library` path:

| file (before) | what it names | class | now |
|---|---|---|---|
| `App/bundle` | `<mach-o/dyld.h>` (`_NSGetExecutablePath`), the bundle's `Contents/` layout | OS glue | `Platform/MacOS/Folders.cpp` (`Platform::executableDir`, `resourcesDir`, `bundleParentDir`) |
| `App/data_folder` | `HOME`, `~/Library/Application Support/zdecomp` | OS path inside a portable file | the path is `Platform::userDataDir` (`Platform/MacOS/Folders.cpp`); `App/DataFolder.cpp` is portable |
| `App/bench_stats` (source and header) | mach, libproc, `getrusage`, libmalloc's `malloc_logger`, dlfcn, `pthread_*_np` | OS glue | `Platform/MacOS/BenchStats.cpp`; the interface is `App/Bench.h` |
| `App/` the plist, the icon and the clone scripts, `zombi_app` (cmake) | the .app bundle, `sips`, `iconutil`, APFS `cp -c`, `MACOSX_BUNDLE_*` | OS packaging | `Platform/MacOS/` (plist, icon and clone scripts) and `Platform/MacOS.cmake` (the bundle); `App/App.cmake` keeps the portable executable |
| `DebugFeatures/debug_features` (the `.mm`), its cmake file | no Objective-C at all; `-framework AppKit`, `-framework Metal` | portable | `DebugFeatures.cpp`; no framework |
| `Overlay/status_overlay_draw` (the `.mm`) | AppKit: `NSApp.windows.firstObject.backingScaleFactor` (one call) | OS glue (one call) | the call is `Platform::windowBackingScale` (`Platform/MacOS/WindowScale.mm`); the overlay is one `StatusOverlay.cpp` |
| `Overlay/text_renderer` (the `.mm` and the header) | AppKit, CoreText, Metal; the header names `id<MTL...>` in comments only | OS and GPU glue | `Overlay/MacOS/TextRenderer.mm`; the header is portable |
| `Platform/app` (the header) | GPU objects as `Render::GpuHandle`s and a `FrameTarget` (V1, 2026-12-07; `void*` before, comments naming `id<MTL...>`) | portable interface | `Platform/Platform.h` |
| `Platform/Sdl/app` (the `.mm`) | SDL3, Metal, QuartzCore (`CAMetalLayer`), `@autoreleasepool` | OS and GPU glue | `Platform/MacOS/App.mm` |
| `Platform/Sdl/folder_dialog` (the `.mm`) | AppKit (`NSOpenPanel`) | OS glue | `Platform/MacOS/FolderDialog.mm` |
| `Platform/Sdl/keyboard`, `gamepad`, `mouse_diag` | SDL3 only | portable | `Platform/Sdl/SdlInput` |
| `Platform/macos/audio` | AudioToolbox, CoreAudio | OS glue | `Platform/MacOS/Audio.cpp` |
| `Render/frame_pool` (the header), `Render/Metal/frame_pool` (the `.mm`) | Foundation (`@autoreleasepool`) | OS glue | `Platform::inFramePool` (`Platform.h`), `Platform/MacOS/FramePool.mm` |
| `Render/Renderer.h` | GPU objects as handles; `kColorFormat`, `kDepthFormat` are `PixelFormat` words each backend maps (V1; `void*` and `MTLPixelFormat` numbers before) | portable interface with Metal's shape (see the README of `Platform`) | unchanged |
| `Render/Metal/*.mm` (31) and `*.h` (5) | Metal (`<Metal/Metal.h>`, `id<MTL...>`); `Renderer.mm` also CoreGraphics and ImageIO (the PNG writer); `Resources.mm` CoreFoundation (the clock); `BenchSupport.mm` swizzles Metal's encoder classes and uses an autorelease pool | GPU backend | stays in `Render/Metal/`; listed in `Platform/MacOS.cmake` |
| `Render/DebugCollision.*` | none | portable | unchanged |
| `engine/CMakeLists.txt`, `Overlay/Overlay.cmake`, `DebugFeatures/DebugFeatures.cmake` | `-framework Metal`, `CoreGraphics`, `ImageIO`, `Foundation`, `QuartzCore`, `AudioToolbox`, `CoreAudio`, `AppKit`, `CoreText` | OS build | every `-framework` is in `Platform/MacOS.cmake` |
| `Platform/Sdl3.cmake` | `SDL_AUDIO` off (the sound is CoreAudio), the SDL options | portable | unchanged |

`__APPLE__` is named in no file of `Host/`; the only use in `engine/src` is `Gear/Types.h` (the thread's quality of service, shared by both sides), and `LyN/SaveGame/SaveImplementation.cpp` spells the `~/Library` default of the saves itself (wave 5.8's module; `Platform::userDataDir` is the function it takes over).

What changed in the build: `engine/CMakeLists.txt` lists `Render/DebugCollision.cpp` for `zd_render` and `Platform/Sdl/SdlInput.cpp` for `zd_platform` and includes `Platform/MacOS.cmake` under `if(APPLE)` after the portable targets exist; `MacOS.cmake` adds the macOS and Metal sources with `target_sources`, the frameworks, `-fobjc-arc` for the `.mm` files and the bundle. No compile flag changed (`-fobjc-arc` on `DebugCollision.cpp` is gone: it is a C++ file with no Objective-C), and the object code is identical (the fingerprint compare, `DebugFeatures.cpp` apart: it lost its Objective-C image-info section).
