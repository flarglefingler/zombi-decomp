# AmbientOcclusion: the AO's constants

Original: the exe's screen-space AO (`0x51A6B0`, the sample pattern `0x51B320`) and the LDR bloom batch's block.
Namespace: `Host::Render`      Folder before: `Host/Render/Metal`
Holds: `AmbientOcclusion.h` / `AmbientOcclusion.cpp` (`AoUniforms`, the 32-offset sample pattern, the quarter-size target sizes, the blur shifts of each pass: `buildAoUniforms`) and `AmbientOcclusionBloom.h` (the LDR bloom's constant block). The passes are `engine/src/Host/Render/Metal/AmbientOcclusionBloom.mm`.
V2 of [vulkan-backend.md](../../../../../docs/after-finishing/vulkan-backend.md): plain C++ that stood in `Metal/` and holds no Metal call. It is still a part of `Renderer::Impl` and reads the Metal objects through `Render/MetalForPlainCpp.h` (`id<P>` is a reference-counting `GpuRef<P>` there) until V3 replaces them with the GPU layer's handles; `tools/check_neutral_render.py` checks the rule that keeps that safe.
