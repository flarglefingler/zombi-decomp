# Lights: the lights of a frame

Original: the exe's light collection (`0x505630`, `0x4AEF60`) and its forward pick (`0x4CF280`).
Namespace: `Host::Render`      Folder before: `Host/Render/Metal`
Holds: `Lights.cpp` (the light list `setLights` and the run-time objects' lights `collectLightItems`, the bounds and reach the culling takes, the forward pick of a draw) and `Lights.h` (the structs of the light list). The environment lights' captures and the tiled culling pass are `engine/src/Host/Render/Metal/Lights.mm`.
V2 of [vulkan-backend.md](../../../../../docs/after-finishing/vulkan-backend.md): plain C++ that stood in `Metal/` and holds no Metal call. It is still a part of `Renderer::Impl` and reads the Metal objects through `Render/MetalForPlainCpp.h` (`id<P>` is a reference-counting `GpuRef<P>` there) until V3 replaces them with the GPU layer's handles; `tools/check_neutral_render.py` checks the rule that keeps that safe.
