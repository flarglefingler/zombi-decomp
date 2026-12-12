# Resources: materials, the warm-up and the sweep

Original: the exe's material layers (`K3D_material_*`) and its resource lifetime.
Namespace: `Host::Render`      Folder before: `Host/Render/Metal`
Holds: `ResourceStats.h` (the shared GPU resource inventory), `Resources.cpp` (which layers draw in each pass, `gpuMaterial` and the setup of each material class, the warm-up over the loading frames and the sweep of earlier states' resources) and `Materials.h` (`GpuMaterial` and the material layer structs). The uploads (`uploadTexture`, `uploadMesh`) and the cached textures are `engine/src/Host/Render/Metal/Resources.mm`.
V2 of [vulkan-backend.md](../../../../../docs/after-finishing/vulkan-backend.md): plain C++ that stood in `Metal/` and holds no Metal call. It is still a part of `Renderer::Impl` and reads the Metal objects through `Render/MetalForPlainCpp.h` (`id<P>` is a reference-counting `GpuRef<P>` there) until V3 replaces them with the GPU layer's handles; `tools/check_neutral_render.py` checks the rule that keeps that safe.
