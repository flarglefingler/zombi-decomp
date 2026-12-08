# ViewSettings: the render settings of a view

Original: the render parameters block the exe resolves per view (`0x480C60`, the groups of `wor::RenderSettings`).
Namespace: `Host::Render`      Folder before: `Host/Render/Metal`
Holds: `ViewSettings.cpp` (the settings of the world modifiers and the render-parameter volumes combined per view: `resolveSettings`, `settingsAt`) and `ViewSettings.h` (`ViewSettings`, `SettingsSource`, the parameter groups). Specified by `docs/formats/postprocess.md`.
V2 of [vulkan-backend.md](../../../../../docs/after-finishing/vulkan-backend.md): plain C++ that stood in `Metal/` and holds no Metal call. It is still a part of `Renderer::Impl` and reads the Metal objects through `Render/MetalForPlainCpp.h` (`id<P>` is a reference-counting `GpuRef<P>` there) until V3 replaces them with the GPU layer's handles; `tools/check_neutral_render.py` checks the rule that keeps that safe.
