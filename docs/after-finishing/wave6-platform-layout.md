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
