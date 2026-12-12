# Particles: the particle geometry of a frame

Original: the exe's particle, trail, effect and GPU sprite drawing (docs/formats/vfx.md, gpu_sprite.md).
Namespace: `Host::Render`      Folder before: `Host/Render/Metal`
Holds: `Particles.cpp` (the quads, trails, effects and GPU sprites built on the CPU: the `collect*` functions that fill the vertices and draw lists, and the mesh particles) and `Particles.h` (their draw records). Their vertex buffers and `drawParticles` are `engine/src/Host/Render/Metal/Particles.mm`.
V2 of [vulkan-backend.md](../../../../../docs/after-finishing/vulkan-backend.md): plain C++ that stood in `Metal/` and holds no Metal call. It is still a part of `Renderer::Impl` and reads the Metal objects through `Render/MetalForPlainCpp.h` (`id<P>` is a reference-counting `GpuRef<P>` there) until V3 replaces them with the GPU layer's handles; `tools/check_neutral_render.py` checks the rule that keeps that safe.
