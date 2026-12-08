# Scene: the draw lists

Original: the exe's K3D view collection (`0x47D820` and the visibility manager's sectors, `0x4A1CC0`: the items a view draws, their LODs and the visibility tests).
Namespace: `Host::Render`      Folder before: `Host/Render/Metal`
Holds: `Scene.cpp` (the draw lists `addInstance`, LOD sets, sectors `updateSectors`, `visible` and the transforms `worldViewProj`) and `DrawItem.h` (the draw item and the helpers that read its volume and matrix).
V2 of [vulkan-backend.md](../../../../../docs/after-finishing/vulkan-backend.md): plain C++ that stood in `Metal/` and holds no Metal call. It is still a part of `Renderer::Impl` and reads the Metal objects through `Render/MetalForPlainCpp.h` (`id<P>` is a reference-counting `GpuRef<P>` there) until V3 replaces them with the GPU layer's handles; `tools/check_neutral_render.py` checks the rule that keeps that safe.
