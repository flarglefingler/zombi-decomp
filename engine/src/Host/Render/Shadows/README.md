# Shadows: which maps are drawn, and what they keep

Original: the exe's shadow map pool (`0x4A0500`, `0x49CC90`) and the sun's cascades (`0x49DA40`, `0x505A40`).
Namespace: `Host::Render`      Folder before: `Host/Render/Metal`
Holds: `ShadowPool.cpp` (which shadowed spots get a map: the pool, the view's collection order of the lights) and `Shadows.cpp` (the spot maps' levels, the spinning lights, the casters' hashes and the redraw rules, the view's sun pick and its cascades). The passes that draw them are `engine/src/Host/Render/Metal/Shadows.mm`.
V2 of [vulkan-backend.md](../../../../../docs/after-finishing/vulkan-backend.md): plain C++ that stood in `Metal/` and holds no Metal call. It is still a part of `Renderer::Impl` and reads the Metal objects through `Render/MetalForPlainCpp.h` (`id<P>` is a reference-counting `GpuRef<P>` there) until V3 replaces them with the GPU layer's handles; `tools/check_neutral_render.py` checks the rule that keeps that safe.
