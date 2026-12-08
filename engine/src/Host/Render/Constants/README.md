# Constants: what the shaders read, and what makes it

Original: the exe's shader constant registers (`Trans_VS_Global`, `ps_GlobalLighting`, `PS_GlobalSmog3D`, the post-process registers).
Namespace: `Host::Render`      Folder before: `Host/Render/Metal`
Holds: `GpuTypes.h` (the structs that mirror the shaders' constant blocks, `FrameUniforms`, `DrawUniforms`, `GpuLight`, their size checks, the view frustum and the sizes every pass shares) and `FrameConstants.h` / `FrameConstants.cpp` (`buildFrameUniforms`: a view's `FrameUniforms` from its settings, camera and the debug switches, a function of its input). `zd_dump --check-frame-constants` (regress `frame_constants`) checks it against the code it was moved out of.
V2 of [vulkan-backend.md](../../../../../docs/after-finishing/vulkan-backend.md): plain C++ that stood in `Metal/` and holds no Metal call. It is still a part of `Renderer::Impl` and reads the Metal objects through `Render/MetalForPlainCpp.h` (`id<P>` is a reference-counting `GpuRef<P>` there) until V3 replaces them with the GPU layer's handles; `tools/check_neutral_render.py` checks the rule that keeps that safe.
