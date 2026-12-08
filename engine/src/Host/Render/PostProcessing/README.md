# PostProcessing: the post chain's constants

Original: the exe's post chain (`0x4B8F70`: remanence `0x5202E0`, DOF `0x51CDA0`, bloom `0x4BAC30`).
Namespace: `Host::Render`      Folder before: `Host/Render/Metal`
Holds: `PostProcessing.h` (the bloom pass's and the post-process mask's constant blocks) and `PostConstants.h` / `PostConstants.cpp` (the remanence, DOF and bloom brightpass and blur blocks as functions of the view's settings). The passes are `engine/src/Host/Render/Metal/PostProcessing.mm`.
V2 of [vulkan-backend.md](../../../../../docs/after-finishing/vulkan-backend.md): plain C++ that stood in `Metal/` and holds no Metal call. It is still a part of `Renderer::Impl` and reads the Metal objects through `Render/MetalForPlainCpp.h` (`id<P>` is a reference-counting `GpuRef<P>` there) until V3 replaces them with the GPU layer's handles; `tools/check_neutral_render.py` checks the rule that keeps that safe.
