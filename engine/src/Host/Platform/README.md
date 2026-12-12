# Platform: what the host needs from an operating system

Original: none. `Host` is what stands in for the exe's Windows and Direct3D layer, plus our own programs; the platform layer is the part of it that talks to the operating system: the window and its frame loop, the keyboard, the mouse and the pads, the audio output, the folder picker, and where the app and the user's files live.
Namespace: `Host::Platform`      Folder before: host/platform
Holds: `Platform.h` (the interface, one header, with `FrameTarget`, the colour target of a frame; the folders `executableDir`, `resourcesDir`, `bundleParentDir`, `userDataDir` and `logDir` are in `MacOS/Folders.cpp`); `Sdl3.cmake` (SDL3, fetched at a pinned release); `MacOS.cmake`, `Windows.cmake` and `Linux.cmake` (each OS's sources, libraries and package: the one per-OS build file; `MacOS.cmake` includes `MacOS/MetalShaders.cmake`, the macOS shader chain; the other two include `Sdl/SdlPlatform.cmake`); the folders `Sdl/` (`SdlInput`: SDL3's keys, pads and mouse diagnostics; `SdlFatalBox`: the message box; and, for Windows and Linux, `SdlWindow`, `SdlApp`, `SdlAudio`, `SdlFolderDialog`, `NoShaderChain.cmake`, `LinkData.cmake`, `SdlPlatform.cmake`), `MacOS/` (the macOS side), `Windows/` and `Linux/` (`Folders.cpp`, `BenchStats.cpp`; Windows also `Console.cpp`/`Console.h`, the terminal of the GUI-subsystem exe, and the manifest `ZOMBI.rc` and `ZOMBI.manifest`).
Wave 6 of the facelift ([wave6-platform-layout.md](../../../../docs/after-finishing/wave6-platform-layout.md)): the portable code and each OS's code are in different folders, and `engine/CMakeLists.txt` names no framework.

## The layout

```
Host/
  Platform/
    Platform.h          the interface the rest of the host calls: portable C++, no Cocoa, no Metal and no Vulkan type (a GPU object crosses it as a `Render::GpuHandle`, the frame's target as a `FrameTarget`)
    Sdl3.cmake          SDL3 built statically into the host (video and gamepads only)
    Sdl/SdlInput.*      SDL3's keyboard to Windows virtual keys, the pads as XInput's four states, the mouse diagnostics: portable
    Sdl/SdlFatalBox.cpp   SDL3's message box, every OS
    Sdl/SdlWindow.* SdlApp.cpp SdlAudio.cpp SdlFolderDialog.cpp   Windows's and Linux's window loop, audio and folder picker on SDL3 alone (a `Presenter` is the renderer backend's side of the window)
    Sdl/SdlPlatform.cmake the part of Windows.cmake and Linux.cmake that is the same
    MacOS.cmake         every macOS source, framework and the .app bundle, included by `if(APPLE)`
    Windows.cmake, Windows/   Folders.cpp, BenchStats.cpp, Console.cpp/.h (AttachConsole for the GUI-subsystem ZOMBI.exe), ZOMBI.rc and its manifest, `if(WIN32)`
    Linux.cmake, Linux/       Folders.cpp, BenchStats.cpp, `elseif(UNIX)`
    MacOS/              App.mm (the window and its frame loop into a CAMetalLayer), FolderDialog.mm, Audio.cpp (CoreAudio),
                        FramePool.mm, WindowScale.mm, Folders.cpp, BenchStats.cpp, Info.plist.in, AppIcon.cmake, CloneData.cmake,
                        MetalShaders.cmake (the shader chain: HLSL to .metallib, see below)
  Overlay/MacOS/        TextRenderer.mm: the status overlay's glyphs through AppKit and CoreText, a Metal pipeline of its own (its shader is the library `zd/overlay/text`)
  Render/Metal/         the renderer's one backend (a GPU API's, not an OS's: it is listed in MacOS.cmake because Metal only exists there)
```

The portable lists (`engine/CMakeLists.txt`, `App/App.cmake`, `Overlay/Overlay.cmake`, `DebugFeatures/DebugFeatures.cmake`) name no `.mm`, no `-framework` and no `__APPLE__`; the one file that does is `MacOS.cmake`.

## What a new OS folder has to provide (Windows and Linux have it, written 2026-12-07, never run)

Windows and Linux are done as the section below asks, with SDL3 doing the window, the audio and the dialogs (`Sdl/`): their own folders hold only the folders and the benchmark's statistics, and the renderer backend (Vulkan) plugs in through the `Presenter` of `Sdl/SdlWindow.h`. What was built, how, and what is unverified: [windows-linux-port.md](../../../../docs/after-finishing/windows-linux-port.md). The table is what an OS that does not use SDL3 for them would write.


A folder `Platform/<OS>/` with the same file names where the job is the same, and `Platform/<OS>.cmake` (sources, libraries, packaging) that `engine/CMakeLists.txt` includes under its own `if`. The functions of `Platform.h`, all in `Host::Platform` unless said:

| function | job | macOS file |
|---|---|---|
| `createGraphicsDevice`, `run`, `quit`, `rumble`, `displayModes`, `displayPresentationSet` | the window, the frame loop and the display's modes; `createGraphicsDevice` returns the GPU device of the build's backend as a `Render::DeviceHandle` (macOS: Metal's); `run` calls `AppHandler::update` and `render` once per frame and hands `render` the frame's `FrameTarget` (the command buffer and the colour target as handles, their format, size and clear colour: the renderer of that OS's GPU API reads them) | `MacOS/App.mm` |
| `drawFrame`, `surfaceSize`, `AppHandler::drawsOnThread`, `AppHandler::stop` | one frame of the window drawn from any thread (the drawable, the `FrameTarget` made of its pass and command buffer, the present), and the drawable's size (`drawFrame`'s `outputRead` says the frame reads its drawable back, which makes the layer readable for it; framebuffer-only otherwise): the render thread's present (`Host/Render/RenderThread.h`, [render-thread.md](../../../../docs/after-finishing/render-thread.md)). With `drawsOnThread()` the loop reads the input and calls `update()` and leaves the frame to the handler; a port's present surface is these two functions (`acquire` and `present`, [render-thread.md](../../../../docs/after-finishing/render-thread.md) 6) | `MacOS/App.mm` |
| `AudioOutput::open` | the default output device pulling stereo float32 frames from a callback | `MacOS/Audio.cpp` (CoreAudio) |
| `chooseFolder` | a native "choose a folder" dialog | `MacOS/FolderDialog.mm` |
| `fatalBox` | a blocking message box with a title, a text and one button (the exe's `MessageBoxA(..., MB_ICONERROR)`): the windowed game's start-up failures, uncaught exceptions and failed asserts (`Gear/Logging/FatalBox.h`; `Host/App/Main.cpp` hands it to Gear). SDL3's `SDL_ShowSimpleMessageBox` serves any OS SDL supports | `Sdl/SdlFatalBox.cpp` (every OS) |
| `clipboardSet` | the clipboard's text (the co-op lobby's COPY ADDRESS); false without a window. SDL3's `SDL_SetClipboardText` serves any OS SDL supports | `Sdl/SdlClipboard.cpp` |
| `executableDir`, `resourcesDir`, `bundleParentDir` | where the program and its parts are (the Data folder is looked for there) | `MacOS/Folders.cpp` |
| `userDataDir` | the folder for the game's own files (saves, config); the `ZD_SAVE_DIR` and `ZD_CONFIG_DIR` switches override it where the files are used. The save lookup in `LyN/SaveGame` is the other place that spells `~/Library/Application Support/zdecomp`; it goes through this function when wave 5.8 reaches that module | `MacOS/Folders.cpp` |
| `inFramePool` | runs a body the way one window frame runs (a macOS autorelease pool; an OS without such a scope calls the body) | `MacOS/FramePool.mm` |
| `windowBackingScale` | the live window's pixels per point (1 without a window) | `MacOS/WindowScale.mm` |
| `Host::App::Bench::processStats`, `threadCpu`, `startAllocCounting`, ... (`App/Bench.h`) | the benchmark's process measurements (CPU time, instructions, memory, malloc counts); optional: a port may give empty answers | `MacOS/BenchStats.cpp` |
| `zd_platform_shader_library` (a CMake function, called by `engine/shaders/Shaders.cmake`) | how an HLSL library becomes the shader library the renderer of that OS loads (and the overlay's text renderer, `zd/overlay/text`): macOS runs glslang, `zd_spirv_to_msl`, `metal` and `metallib` and checks at configure that the compilers are installed; a Vulkan or Direct3D backend keeps the SPIR-V or runs DXC instead ([shader-rewrite.md](../../../../docs/after-finishing/shader-rewrite.md) 3.4) | `MacOS/MetalShaders.cmake` |
| `Host::Overlay::TextRenderer` (`Overlay/TextRenderer.h`) | the overlay's text over the finished frame: glyphs, a quad pipeline | `Overlay/MacOS/TextRenderer.mm` |

The keyboard, the pads and the mouse come from SDL3 on every OS (`Sdl/SdlInput`), so a port reuses them as they are. `MacOS/App.mm` joins SDL's events and the Metal layer in one class (`Loop`); a port with another GPU API splits the SDL half (the events, the capture, the focus) from the half that presents.

## What a second renderer backend would have to implement

The Vulkan backend's design, its spike and its plan are in [vulkan-backend.md](../../../../docs/after-finishing/vulkan-backend.md) (2026-11-30); this section is the interface it starts from.

`Render/Renderer.h` is the interface the host calls; a backend is a folder beside `Render/Metal/` that defines `Host::Render::Renderer` with the same public functions. The header names no Metal type (the GPU objects cross it as handles, `Render/GpuHandle.h`: the device, the `FrameTarget`'s command buffer and pass, the overlay's texture), but five things behind it are Metal's and a second backend replaces them:

- `Renderer(DeviceHandle device, shaderDir)`: the device handle (`Platform::createGraphicsDevice`'s) and a folder of one shader library per `shaders/<dir>/<name>` (`.metallib`, built from the HLSL: [shader-rewrite.md](../../../../docs/after-finishing/shader-rewrite.md)).
- `kColorFormat` and `kDepthFormat` are `PixelFormat` words (`Render/PixelFormat.h`: `Bgra8Unorm`, `Depth32Float`) that the backend maps to its own formats: Metal's are `Render/Metal/PixelFormatMetal.h` (`MTLPixelFormat` 80 and 252).
- `encode(target, camera)`, `draw(submission, target)`, `captureOutput(target, path)` take a `Platform::FrameTarget` and `submitOffscreenFrame` makes one; its `commandBuffer` and `pass` handles hold Metal's command buffer and render pass descriptor, and the window's `AppHandler::render` hands the target through.
- `setOverlay`, `setDebugOverlay` and `setConsoleOverlay` call back with `(CommandBufferHandle, TextureHandle, width, height)`: `Overlay/MacOS/TextRenderer.mm` draws into a Metal texture, so a port needs a text renderer for its API.
- `DrawCounters` and `enableDrawCounters` are Metal's encoder classes swizzled at run time (`Render/Metal/BenchSupport.mm`); `ResourceStats` is the device's allocated size (`MTLDevice`).

What every backend does with the rest: upload the scene's meshes, textures and materials (`setScene`, `prepareSceneResources`, `setVisualItems`, `setTextureProjectors`...), the lights and their shadow maps, the G-buffer and its lighting, the forward and refraction layers, the post chain (bloom, depth of field, fog, anti-aliasing, grading), the particles, trails and GPU sprites, FIRe's HUD (`LyN::FIRe`'s `Interface`, `Render/Metal/UserInterface.mm`), STR's text, Bink video frames (YCbCr planes to RGB), the debug draws (`setCollision`, `setNavMesh`, `pick`), the benchmark hooks and `renderToPng`. Everything passes its draws in the order `Render/Metal/Renderer.mm` encodes them: the renders are compared pixel for pixel against the Metal ones (`tools/regress.sh --renders`), so a backend must keep the pass order and the shaders' arithmetic.

Which backend a run uses: one backend is built into a program (`Render/Backend.h`), and `ZD_RENDER_BACKEND` names the one a run asks for; `metal` is the only name today, any other value is an error that lists the backends that exist (`Host/App/Viewer.cpp` checks it before anything is drawn). The three structs the shaders read byte for byte, `FrameUniforms`, `DrawUniforms` and `GpuLight` (`Render/Constants/GpuTypes.h`, `include/CommonReg.hlsli`), have their sizes and last offsets checked at build time against what `spirv-cross --reflect` reports for the build's SPIR-V.
