# Vulkan pass commands

Original: host implementation. The pass bodies and their references to the original renderer live in the shared renderer sources.
Namespace: `Host::Render::Vulkan` for runtime state and presentation. The pass-facing types use the names expected by the portable GPU handles.
Holds: `Translate.py` (generates plain C++ from the existing pass bodies at configure time), `Formats.h` (format and state mappings), `Commands.h` (pass interface), `Runtime.h` (device and frame ownership), `Presentation.h` and `Presentation.cpp` (SDL presenter, queue and frame timing), `Resources.cpp` (GPU objects, shader modules and deferred uploads), `Draw.cpp` (graphics and compute pipelines, render passes and descriptor binding), `Transfer.cpp` (copies and readback), `Overlay.cpp` (FreeType batches) and `Offscreen.cpp` (offscreen frames and statistics).

The compiler thread prepares triangle-list pipelines for declared attachment formats. The render thread looks up the same variants under a per-pipeline lock and builds other topologies and formats on demand. Shutdown joins the compiler before releasing shader modules and pipeline layouts.

The frame stages pending textures after successful image acquisition or at the start of an offscreen command buffer. Descriptors are cached by layout and ordered buffer, sampler and image bindings until the frame pool resets. Uniform offsets are supplied at bind time. Resource tracking runs on every draw, including cache hits. SPIR-V NonWritable decorations distinguish storage reads from possible writes.

The frame retains each referenced object until its fence signals. An image upload or layout transition interrupts dynamic rendering. The next draw resumes with attachment loads so earlier draws survive. The GPU handle spellings in these files do not require Apple SDK headers.
