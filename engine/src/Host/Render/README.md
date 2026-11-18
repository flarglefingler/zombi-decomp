# Render: The Metal renderer

Original: none. `Host` is what stands in for the exe's Windows and Direct3D layer, plus our own programs; the Metal renderer.
Namespace: `Host::Render`      Folder before: host/render
Holds: `Renderer.h` (the renderer's interface: portable C++, GPU objects as `void*`) and `DebugCollision.cpp` and `DebugCollision.h` (the collision overlay's triangles); the folder `Metal/` (the one backend). A second backend would be a folder beside it; see `Platform/README.md`.
