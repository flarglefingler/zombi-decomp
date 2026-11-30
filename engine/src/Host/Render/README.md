# Render: The Metal renderer

Original: none. `Host` is what stands in for the exe's Windows and Direct3D layer, plus our own programs; the Metal renderer.
Namespace: `Host::Render`      Folder before: host/render
Holds: `Renderer.h` (the renderer's interface: portable C++, GPU objects as `void*`), `FrameSubmission.h` (what the host hands the renderer for a frame: the camera, the size, the run-time items, the clock steps, the capture request; `Camera` and `Display` are here), `FireRecording.h` and `FireRecording.cpp` (a FIRe player's draw recorded as the calls it made on the render device, replayed by the draw), `RenderThread.h` and `RenderThread.cpp` (the exe's K3D_Render thread and its hand-over, backend-neutral) and `DebugCollision.cpp` and `DebugCollision.h` (the collision overlay's triangles); the folder `Metal/` (the one backend). A second backend would be a folder beside it; see `Platform/README.md`.
