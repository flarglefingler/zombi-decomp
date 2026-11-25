# Overlay: The status overlay and its text renderer, ours alone and never in the engine's way

Original: none. `Host` is what stands in for the exe's Windows and Direct3D layer, plus our own programs; the status overlay and its text renderer, ours alone and never in the engine's way.
Namespace: `Host::Overlay`      Folder before: host/overlay
Holds: `StatusOverlay.cpp` and `StatusOverlay.h` (the status overlay's lines and drawing), `BuildInfo.cpp` and `BuildInfo.h` (the build's commit, its own translation unit so only it recompiles with a new commit), `TextRenderer.h` (the plain text renderer's interface); the renderer itself is the OS's: `MacOS/TextRenderer.mm` (CoreText glyphs, a Metal pipeline whose shader is `engine/shaders/zd/overlay/text.hlsl`, built with the others and loaded from the app's `Resources/shaders`). `Overlay.cmake` and `BuildInfo.cmake` are the build files.
