# The Vulkan backend: design and spike (step 1, 2026-11-30)

> **Status 2026-11-30.** Step 1 of the Vulkan backend is done: this design, and a spike (`zd_vulkan_spike`, built with `-DZD_VULKAN=ON`, section 5) that opens an SDL3 window with a Vulkan surface and swapchain, clears and presents, and draws three of the game's own passes from the SPIR-V the build already keeps: the display gamma ramp (with two gammas), the post chain's 2x2 downscale with its baked sampler, and the shaft composite, which reads the target as a subpass input. Each pass is drawn again through Metal with the game's `.metallib` libraries, and **on this Mac (MoltenVK 1.4.2 over the Apple M4) every pixel of every pass is identical to Metal's**, with **no validation-layer message**. That number is a floor, not a promise: MoltenVK turns the same SPIR-V into the same Metal shaders (section 5.4). Nothing of the renderer moved: the Metal build, with the option off, is the build it was. The game does not use Vulkan yet; the plan to make it do so is section 7.
>
> **V1 (Seams) done 2026-12-07:** the renderer/host interface no longer names Metal (section 7, row V1, for what was done). The Metal build is unchanged: the object code of every file that should not change is identical (`tools/cleanup_asm_compare.py`), the renders and texts are those of the baselines.
>
> **Decided by the user (2026-11-30):** the backends are Metal and raw Vulkan only (no SDL_GPU, no Direct3D 12; the seam is kept clean for someone who adds them). macOS keeps drawing through Metal and its output does not change. Vulkan is for Windows and Linux, and is developed and tested on this Mac through a Vulkan-on-Metal driver (MoltenVK here; KosmicKrisp when it is installed). iOS stays on Metal.

## 1. The decisions, on one page

| What | Decision | Evidence |
|---|---|---|
| The floor | Vulkan **1.3**, with `dynamicRendering` and `synchronization2`; `VK_KHR_dynamic_rendering_local_read` (core in 1.4) for the three framebuffer-fetch shaders, with a copy and a blend fallback where a driver lacks it | 3.1; MoltenVK 1.4.2 reports all three, and the spike draws `ps_MulConst_Shaft` through local read with no validation message |
| Memory | **VMA** (Vulkan Memory Allocator, one MIT header), fetched at a pinned release like SDL3 | 3.2; the Safe House holds 1,537 textures, the specification guarantees 4,096 allocations |
| Binding | The four descriptor sets the HLSL macros already give (buffers, textures, samplers, input attachments); layouts reflected from the SPIR-V; textures in one set per material; constants in a per-frame ring with dynamic offsets | 3.3, 3.4; all 116 entry points use at most four sets; the renderer makes 3,386 texture binds a frame |
| Synchronisation | One queue, three frames in flight, `synchronization2` barriers inferred from a small per-image state tracker, one render-finished semaphore **per swapchain image** | 3.5; the spike's first version failed the validation layer on a descriptor set shared by two frames |
| SPIR-V | The build keeps the `.spv` it makes for Metal; a build-time pass adds `Invariant` to the vertex positions the Metal chain marks, and fixes `Pow`; `cs_cull_lights` asks for a subgroup of exactly 32 | 3.6 |
| Loading | A table of function pointers filled through SDL's `vkGetInstanceProcAddr`: the build needs the Vulkan **headers** only, never the loader | 3.7; the spike builds and runs that way |
| Conventions | A viewport with a negative height (Metal's clip space has +y up), `D32_SFLOAT_S8_UINT` for the G-buffer, the Metal formats' Vulkan twins | 3.8; the spike's passes match Metal pixel for pixel |
| Where it lives | `Host/Render/Vulkan/` (the backend), `Host/Platform/Sdl/` (a portable window loop), a `Windows` and a `Linux` folder in `Host/Platform`; a CMake cache variable picks one backend per build, `ZD_VULKAN` (off) builds the spike beside the Metal game | 3.9, 3.10 |
| How the renderer is shared | **A thin GPU layer under the renderer's passes, so the pass code is written once** (section 4), not a copy of the 20,000 lines | 4 |
| Regress | A `--backend` option with its own baselines and a per-case tolerance; the Vulkan-on-Metal run is held to the Metal baselines' own rule | 6 |

## 2. What the renderer's interface is today

### 2.1 What crosses `Renderer.h`

`Host::Render::Renderer` (`Render/Renderer.h`, 327 lines) is plain C++ with the GPU objects as `void*`. What the host gives it: the scene (`setScene`, `prepareSceneResources`), the frame's items (`setVisualItems`, `setLightItems`, `setRuntimeParticles`, `setTrailItems`, `setEffectItems`, `setSpritePacks`, `setTextureProjectors`, `setObjectPlacements`, `setRenderParams`), FIRe's players and the display entries (`setFire`, `setDisplays`), the engine's clocks (`advance`), the overlays (`setOverlay`, `setDebugOverlay`, `setConsoleOverlay`), and per frame a `FrameSubmission` (`takeSubmission`, `draw`; `Render/FrameSubmission.h`: the camera, the size, the items, the clock steps, the capture request). What it gives back: `FrameStats` (draw calls), the sectors' text, a PNG (`renderToPng`, `renderSequenceToPngs`, `captureOutput`), the benchmark's offscreen frames (`submitOffscreenFrame`, `offscreenGpuMs`), the draw counters and the resource sizes.

The host above it is already Metal-free: `Host/App/Viewer.cpp` (3,000 lines) names Metal in two places, `Platform::createMetalDevice()` (lines 1961 and 2022) and comments; it draws through `Platform::drawFrame(width, height, encode(commandBuffer, pass), outputRead)`, which the render thread calls (`Render/RenderThread.*`, [render-thread.md](render-thread.md)); everything else in `Host/` (`Overlay`, `DebugFeatures`, `Console`, `FireRecording`, `DebugCollision`, `ShaderManifest`) is plain C++ except the text renderer (2.2).

### 2.2 What is Metal in the interface (the places a second backend replaces)

1. `Renderer(void* device, shaderDir)`: the `id<MTLDevice>` and a folder of `.metallib` libraries.
2. `kColorFormat = 80`, `kDepthFormat = 252`: `MTLPixelFormat` numbers written as integers.
3. `encode`, `draw`, `captureOutput`, `submitOffscreenFrame` take and make Metal's `id<MTLCommandBuffer>` and `MTLRenderPassDescriptor*` as `void*`; `Platform::drawFrame` makes them (`Host/Platform/MacOS/App.mm`: the drawable, the pass cleared to grey, the command buffer, the present).
4. `setOverlay`, `setDebugOverlay`, `setConsoleOverlay` call back with `(void* commandBuffer, void* texture, width, height)`: `Overlay/MacOS/TextRenderer.mm` (356 lines) rasterises glyphs through CoreText and draws them with a Metal pipeline of its own. **A Windows or Linux build needs a text rasteriser of its own** (DirectWrite or FreeType, or a bitmap font) and a pipeline in the backend's API; it is a step of the plan (7, V5).
5. `DrawCounters` and `enableDrawCounters` are Metal's encoder classes swizzled at run time (`Host/Render/Metal/BenchSupport.mm`, 610 lines), and `ResourceStats` is `MTLDevice`'s allocated size; `GpuProfiler.mm` reads Metal's counter sample buffers. A Vulkan build has its own (query pools, VMA's statistics) or none at first (the benchmark is a macOS tool).

### 2.3 What is Metal inside `Metal/`

`Render/Metal/` is 20,501 lines in 21 `.mm` and 16 `.h` files that share one struct, `Renderer::Impl` (`RendererImpl.h`, 1,644 lines, 311 of them naming a Metal type). Counting the lines of each file that name a Metal type or call (a grep for `MTL`, `id<`, the encoder's selectors; an upper bound, one line is often one call):

| File | Lines | Metal lines | What it is |
|---|---|---|---|
| `Scene.mm`, `ViewSettings.mm`, `ShadowPool.mm` | 980, 1,011, 109 | 1, 0, 0 | The draw lists, LODs, sectors and placements; the view's render settings and their blending; which shadowed spots get a map. **Already backend-neutral.** |
| `GpuTypes.h`, `DrawItem.h`, `Materials.h`, `Lights.h`, `ViewSettings.h`, `Particles.h`, ... | 224, 191, 295, 45, 201, 34 | 12, 3, 19, 0, 2, 0 | The structs that mirror the shaders' constant blocks and the materials. Neutral except the `id<MTLTexture>` members of `GpuMaterial` and a few formats. |
| `Lights.mm` | 1,218 | 55 | Light collection, forward-light picking, culling inputs, environment light bookkeeping; the cube captures and buffers are the Metal part. Mostly neutral. |
| `Particles.mm` | 712 | 13 | The quads, trails, effects and GPU sprites built on the CPU; only the vertex buffers are Metal. Mostly neutral. |
| `Resources.mm` | 1,165 | 68 | Which textures and materials a draw needs, the sweep of old ones, the `.mta` to `GpuMaterial` rules; `uploadTexture`, `uploadMesh` are the Metal part. Mostly neutral. |
| `VisualItems.mm`, `Forward.mm`, `FrameBuffers.mm`, `FinalShading.mm` | 604, 659, 333, 59 | 22, 57, 37, 14 | The run-time visuals, the forward list, the G-buffer's draw of one item: logic with the encoder calls in it. |
| `Shadows.mm` | 1,118 | 115 | The spot maps' levels and redraw rules, the sun's cascades (neutral), and the passes that draw them. |
| `Renderer.mm` | 2,450 | 271 | The frame. `encodeScene` is about 850 lines of which the first 200 pack `FrameUniforms` (neutral) and the rest build the particle and trail vertices and encode the G-buffer, lights, shafts, fog, sky and smog passes. |
| `Device.mm` | 1,077 | 270 | The 58 `makePipeline` calls (and loops over the blend, decal and mask slots that multiply them), every sampler, the render targets. Metal's. |
| `PostEffects.mm`, `PostProcessing.mm`, `Projectors.mm`, `AmbientOcclusionBloom.mm`, `UserInterface.mm`, `Debug.mm` | 592, 657, 516, 316, 851, 793 | 88, 100, 86, 59, 153, 101 | The passes of the post chain, the lens flares, the refraction, the projectors, FIRe, STR, Bink, the debug draws: each a short CPU decision and its encoding. |
| `BenchSupport.mm`, `GpuProfiler.mm` | 610, 186 | 86, 23 | The benchmark's hooks. Metal's. |

The renderer's Metal surface is not wide, but it is used everywhere. Counted over the folder: `setVertexBytes` 41 and `setFragmentBytes` 52 (the constants, inline), `setFragmentTexture` 78, `setFragmentSamplerState` 32, `drawPrimitives` 46 and `drawIndexedPrimitives` 12, `MTLBlendFactor` 70, `MTLLoadActionLoad` 32 and `DontCare` 20, 13 blit encoders (10 `copyFromTexture`), 7 compute encoders (3 `dispatchThreadgroups`, 4 `dispatchThreads`), 16 `newBufferWithBytes` and 14 `newBufferWithLength`, 14 private-storage targets, `setViewport` 18, `setDepthBias` 6, `setCullMode` 10, `setStencilReferenceValue` 5, `setScissorRect` 4. No tessellation, no geometry shaders, no argument buffers, no indirect commands, no heaps, no render-target arrays, no multisampling. **Everything on this list has a direct Vulkan 1.3 counterpart.**

### 2.4 The frame, as the Vulkan backend must keep it

About 50 render, compute and blit passes (the labels of `beginPass` in the source): shadow maps, sun shadow map and mask, the "G-buffer depth" and the G-buffer, texture projectors, deferred lights (after a "light culling" compute pass), shafts and their two blurs, fog, sky, smog, forward (with its opaque depth copy), refraction, lens flare queries and visibility, the LDR bloom batch, the post chain (remanence, DOF, bloom, main, chromatic aberration, the PostProcessMask), the border, the display view, the TV view's copy, the gamma ramp and the viewport, then FIRe, STR, Bink video, the overlays. The renders are compared pixel for pixel, so a backend keeps this order and these arithmetic steps ([../engine.md](../engine.md), Renderer).

## 3. The choices, with the evidence

### 3.1 Vulkan version and features

**Floor: 1.3**, with `dynamicRendering` and `synchronization2`. The choice was between two designs:

| | 1.3 dynamic rendering (chosen) | 1.1 render passes and subpasses |
|---|---|---|
| Pass description | `vkCmdBeginRendering` with the attachments named at the call, like Metal's `MTLRenderPassDescriptor`: the renderer's 50 or so passes port one to one | A `VkRenderPass` and a `VkFramebuffer` per combination of targets, loads and stores, created ahead and cached |
| State | Core 1.3 makes the cull mode, front face, depth test, depth write and compare, stencil ops and the primitive topology dynamic: the renderer sets a depth-stencil state and a cull mode per draw (473 pipeline sets a frame in the Safe House and a depth-stencil set before nearly every one of its 1,176 draws, [../performance_report.md](../performance_report.md) F4), so the pipelines do not multiply by them | Pipelines are baked per state or the 1.0 dynamic set is used: more pipelines |
| The three shaders that read their target | `VK_KHR_dynamic_rendering_local_read` (core in 1.4): the target is an input attachment in layout `RENDERING_LOCAL_READ` inside the same rendering | A subpass with an input attachment and a self-dependency: works on every 1.0 driver |
| Reach | Any driver that has 1.3 (current NVIDIA, AMD and Intel on Windows; Mesa RADV, ANV, NVK on Linux: expected, not tested here) | Any driver, including 1.1-only hardware |

The reach cost is small and the port's other parts need a 1.3 device anyway: the lanes control of 3.6 is `subgroupSizeControl`, a 1.3 feature. The three framebuffer-fetch shaders are the one place the choice shows:

- `ps_MulConst_Shaft` (the shaft composite, one full-screen draw), `ps_LdrBloomComposite` (one full-screen draw): through local read, or, where a driver lacks it, the target is copied to a scratch image (`vkCmdCopyImage`, exact) and the pass reads that as a texture: a second variant of the two pixel stages, built from the same HLSL with a define (the table of variants of [shader-rewrite.md](shader-rewrite.md) 3.2).
- `ps_RenderBloom3D` (many overlapping meshes into the unorm8 bloom batch): its shader adds `bloom * color` to the target it fetched, which is the fixed-function blend `ONE, ONE` ([shader-rewrite.md](shader-rewrite.md) 5, question 7): it is the same sum on a unorm8 target (formed in float and rounded once; exact up to the driver's blend precision, which the first real-hardware run checks), and needs no fetch on any API.

**What the device says here** (MoltenVK 1.4.2 on the Apple M4, `vulkaninfo`, the spike's `driver`, `device`, `features` and `limits` lines): API 1.3.357 at the 1.3 request (1.4.357 when asked), `dynamicRendering`, `dynamicRenderingLocalRead`, `synchronization2`, `timelineSemaphore`, `subgroupSizeControl` (subgroup 32, min 4, max 32), `shaderFloat16`, `textureCompressionBC`, `samplerAnisotropy`, `D32_SFLOAT_S8_UINT` as an attachment, **no** `D24_UNORM_S8_UINT` attachment, `VK_KHR_portability_subset` (a layered driver), `maxPerStageDescriptorSamplers` 16, `maxBoundDescriptorSets` 8, no geometry shaders, no `wideLines`. KosmicKrisp is not installed on this Mac (`/usr/local/share/vulkan/icd.d`, `/opt/homebrew/share/vulkan/icd.d`, `~/.local/share/vulkan/icd.d` are empty, `VK_ICD_FILENAMES` is not set; the only ICD is MoltenVK's in `/opt/homebrew/etc/vulkan/icd.d`); when it is, `VK_ICD_FILENAMES=<its json> zd_vulkan_spike` runs the same passes on it and the spike's `driver` line names the driver. What KosmicKrisp supports (local read in particular) is **not verified**.

### 3.2 The memory allocator

**VMA**, vendored the way SDL3 is: a pinned release fetched into the build folder by CMake (`FetchContent`, a URL and a SHA-256), its header, vk_mem_alloc.h, is one MIT file. The deciding numbers:

- The specification guarantees only **4,096** live `vkAllocateMemory` allocations (`maxMemoryAllocationCount`; MoltenVK says 2^30, which hides the limit on this Mac; NVIDIA's drivers are reported to say 4,096, not checked here). The Safe House holds **1,537 textures** with their mips (560 MiB), plus 260 MiB of targets at 2000 x 1300 and 34 MiB of meshes ([../performance_report.md](../performance_report.md), section 5). One allocation per resource does not fit; the backend sub-allocates from blocks.
- The renderer also needs what an allocator gives for free: persistent mapping for the frame's constant ring and staging, dedicated allocations for the render targets, the memory budget (`VK_EXT_memory_budget`; the resource stats), and the unified-memory case of this Mac next to the discrete-GPU case of a desktop.
- A hand-written block allocator of the size the game needs is about 500 lines; the cases it would have to get right (alignment against `bufferImageGranularity`, host-visible fallbacks, a heap that fills) are what VMA is for. The dependency is one header, MIT, no Homebrew.

Not verified here: the pinned release's SHA-256 (no downloads were made); the CMake fetch is written for Vulkan-Headers in `Render/Vulkan/Vulkan.cmake` and is the pattern. The spike's own `Render/Vulkan/Memory.*` is one allocation per resource and says so; it is the placeholder VMA replaces in step V4a.

### 3.3 Descriptors, against the HLSL binding macros

The macros of `shaders/system/system.hlsli` give every resource a **register space by kind**: buffers (space 0), textures (space 1), samplers (space 2), input attachments (space 3); the register is the Metal slot. glslang turns spaces into descriptor sets and registers into bindings, so the SPIR-V is already Vulkan's: **four sets**, the number every Vulkan driver is required to bind (`maxBoundDescriptorSets` is at least 4). Over the 116 entry points: set 0 appears in 163 resource declarations, set 1 in 170, set 2 in 79, set 3 in 3; no entry uses more than 4 buffers, 12 textures, 4 samplers or 1 input attachment. `spirv-val --target-env vulkan1.3` accepts all 116.

- **Layouts are reflected from the SPIR-V**, not written by hand: bindings are the register numbers and are sparse (`PS_Downscale2x2` has its constant buffer at binding 2 and its sampler at 20), and a buffer binding is a uniform buffer in one shader and a storage buffer in another. The reflector is the decoration reader the spike already has (`SpirvModule`), extended by the types; one `VkDescriptorSetLayout` per distinct signature, cached; the pipeline layout is the four of the entry's stages merged.
- **Baked samplers** (the `//zd:sampler s20 filter=linear mip=none address=mirrored_repeat` lines: 9 in 4 files): in Vulkan they are **immutable samplers in the set layout**, made from the same words. The spike does exactly this for `PS_Downscale2x2` and matches Metal's constexpr sampler pixel for pixel. The build writes the list next to the libraries (`zd_spirv_to_msl` parses the lines today; the Vulkan chain needs the same parser, in the same tool or a shared header) instead of the runtime re-reading HLSL. The host's own samplers (the shadow compare, point and clamp ones, `textureSampler`'s by filter and address) are a small global set bound once per pass; their count is under MoltenVK's limit of 16 per stage.
- **Textures** (set 1): the Safe House makes 1,176 draws and **3,386 texture binds** a frame. A descriptor update per draw would be the cost; instead each `GpuMaterial` owns a set made once when the material is made, and a draw binds it (`vkCmdBindDescriptorSets`, no update). The lighting pass's arrays (10 cube maps, 8 masks) are descriptor arrays in one set (`maxPerStageDescriptorSampledImages` is at least 16 by the specification, 256 on MoltenVK).
- **Not used:** push descriptors, descriptor indexing and descriptor buffers (not needed at 12 textures an entry, and the last two are not on every driver), argument buffers.
- **What the spike found:** a descriptor set that two frames in flight both rewrite is an error the validation layer reports (`VUID-vkUpdateDescriptorSets-None-03047`); the sets are per frame in flight, as the constants' ring is (3.4). Every pass of the spike is made that way.

### 3.4 Constants

Metal passes 93 blocks inline (`setVertexBytes` 41, `setFragmentBytes` 52, plus `setBytes` 5). The Vulkan twin is **one host-visible ring buffer per frame in flight**, written once per use and bound with a **dynamic uniform-buffer offset** (set 0, `VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC`): `DrawUniforms` is about 0.7 KB, `FrameUniforms` more, both well past the 128 bytes of push constants every driver guarantees. The ring aligns each block to `limits.minUniformBufferOffsetAlignment` (16 on this Mac, up to 256 on some desktop GPUs: the spike reads it from the device and the ring must never assume 16). `FrameBuffers.take(device, stamp, data, size)` (`Metal/FrameBuffers.*`), the renderer's recycled per-frame buffers, is the shape: the ring replaces it behind the same call. Structured and storage buffers (`bounds`, `tileMasks`, the stencil positions) are the rest of set 0.

The three structs that exist twice (`FrameUniforms`, `DrawUniforms`, `GpuLight`: `Host/Render/Metal/GpuTypes.h` and `include/CommonReg.hlsli`) get the size check [shader-rewrite.md](shader-rewrite.md) 3.1 asks for (`static_assert` against `spirv-cross --reflect`), before the Vulkan backend relies on their layout.

### 3.5 Synchronisation and frames

- **One queue** (graphics, compute and transfer, like Metal's one `MTLCommandQueue`), **three frames in flight** (the layer's three drawables today, `kBenchDrawableSlots`). A frame has a command pool, a fence, the constant ring and its descriptor pool; the swapchain's images have **one render-finished semaphore each** (the presentation engine holds the semaphore until the image comes back, so one per frame in flight is a race that validation reports; the spike's swapchain does it per image and ran clean).
- **`synchronization2`** (`vkCmdPipelineBarrier2`, `vkQueueSubmit2`): the stage and access of a barrier are named in one struct, which a state tracker fills.
- **Barriers are inferred, not hand-placed.** The frame has about 30 targets read and written by 50 passes. Each image carries its last layout, stage and access; a pass names how it uses an image (colour attachment, depth attachment, sampled, input attachment, storage, transfer source or destination) and the layer emits the barrier when the use changes. This is the Vulkan work Metal does not need and is the reason for the GPU layer of section 4.
- **Uploads.** Metal fills a texture with `replaceRegion` (no staging, [../performance_report.md](../performance_report.md) section 7). Vulkan uploads through a staging ring and `vkCmdCopyBufferToImage` on the same queue (a transfer queue and a timeline semaphore are a later refinement; `timelineSemaphore` is there on every device that matters), at most a budget a frame during the level's loading frames (`prepareSceneResources` already spreads the preparation).
- The render thread's present (`Platform::drawFrame`, [render-thread.md](render-thread.md) 6) is acquire, record, submit (wait the acquire semaphore, signal the image's), present; an out-of-date or suboptimal swapchain recreates it and drops the frame, as a size mismatch does today.

### 3.6 SPIR-V: what the build must do to what it already makes

The build already keeps the SPIR-V (`build/shaders/hlsl/<library>/<entry>.spv`, 116 files, made by `glslangValidator --target-env vulkan1.1` and consumed by `zd_spirv_to_msl`); **no change to the Metal chain was needed or made**, and the Metal libraries are byte-identical. The Vulkan chain finishes the same files:

1. **`Invariant`.** `zd_spirv_to_msl` marks every vertex stage's `BuiltIn Position` invariant, except the 12 entries flagged `noinvariant`, and Metal compiles with `-fpreserve-invariance`: the game's ISOLATE, so that the layers of one object, drawn by different shaders against `LESSEQUAL` depth, agree to the bit ([../engine.md](../engine.md), Transforms and depth). Vulkan's equivalent is the SPIR-V `Invariant` decoration, which drivers honour by not fusing differently in two shaders. `Render/Vulkan/SpirvModule.cpp` adds it (`markPositionInvariant`: an `OpDecorate ... Invariant` after the `BuiltIn Position` decoration, ~30 lines, no SPIRV-Tools needed), and the spike runs it on `vs_Copy` with a clean validation layer, and on all 42 vertex stages of the build (`--check-invariant`: 42 of 42 have a position to mark and the patched files pass `spirv-val`). **In the backend it belongs to the build** (a `zd_spirv_finish` step in the Vulkan chain, driven by the same `noinvariant` flags in `Shaders.cmake`), not the loader, so the flags stay in one place and the manifest can say what was done. What it buys on a real GPU is **not verified**: the proof is the cases that are the known probes (`nursery_water`, `nursery_decals`, [shader-rewrite.md](shader-rewrite.md) 4) drawing through the full renderer.
2. **`Pow`.** `zd_spirv_to_msl` writes SPIR-V's `Pow` back as Metal's `pow` because `powr` is undefined for a zero base and a zero exponent, which turned a draw without a specular power dark. GLSL.std.450's `Pow` has the same hole (its result is undefined for `x = 0` with `y <= 0`), and a driver that computes `exp2(y * log2(x))` gets a NaN there (not tested: no such driver here). **12 of the 116 entry points use `Pow`.** The finishing step replaces `Pow` with the guarded form (`y == 0 ? 1 : pow(x, y)`) in those entries, so the Vulkan result is the Metal one wherever Metal defines it.
3. **`cs_cull_lights` assumes 32 lanes.** Its 32-bit mask word is a `WaveActiveBallot` of 32 lights, one per lane (`zd/lighting/lightCulling.hlsl`); on a GPU whose subgroup is 16 (some Intel) or 64 (some AMD) it is wrong. Vulkan 1.3 can ask for the size: `VkPipelineShaderStageRequiredSubgroupSizeCreateInfo` with 32 and `computeFullSubgroups`, valid when `minSubgroupSize <= 32 <= maxSubgroupSize`. **The device here says 4 to 32** (subgroup 32), so the request works on this Mac; the context reports both numbers. Where 32 is not in the range, a second kernel variant builds the word from shared memory. The kernel is built from the one HLSL (the table of variants again).
4. **`half`.** One entry point has the `Float16` capability, `PS_ComputeZoomBlur` (the `HALF` library of `postprocess_main`); the other 115 are 32-bit. It needs `shaderFloat16` (a 1.2 feature, true on this device and on current desktop drivers); a driver without it gets the library built without `HALF`: its zoom blur then differs by at most the 5 levels [shader-rewrite.md](shader-rewrite.md) 4 measured for 32-bit `half`. FIRe's `min16float` is 32-bit on both backends today.
5. **Specialisation constants.** The only entries with `SpecId` are FIRe's three (`PS_FireBasicTex`, `VS_FireBasicTex`, `VS_FireBasicTexUVGen`: six `[[vk::constant_id]]` constants); Metal's function constants become `VkSpecializationInfo` at pipeline creation, one pipeline per used combination (FIRe's pipelines are the ones the renderer makes when it sees a draw, `UserInterface.mm`).
6. **The shader manifest** (wave 8d) names the libraries and entries: the Vulkan chain writes the same file with its own extension (`.spv` per entry in a folder per library) and the tools' versions (`glslangValidator`, the finishing step), as the macOS chain does for its tools.

### 3.7 The Vulkan function table, the headers, what is vendored

`Render/Vulkan/FunctionTable.h` is one table of function pointers filled through `vkGetInstanceProcAddr`, which SDL3 provides after `SDL_Vulkan_LoadLibrary` (`SDL_Vulkan_GetVkGetInstanceProcAddr`); device functions come from `vkGetDeviceProcAddr`. Nothing links `libvulkan`: a Windows or Linux build needs only the **headers** (a folder holding vulkan/vulkan.h: the SDK's, the distribution's `vulkan-headers`, Homebrew's here, or Khronos's Vulkan-Headers fetched at a pinned release by `Render/Vulkan/Vulkan.cmake` when none is found). The table has about 100 entries today (the spike's) and an entry is one line. This is `volk`'s idea in 150 lines, without the dependency. Loader lookup is SDL's (the platform's usual names), then the path given with `--loader` or a platform default.

On this Mac the layers of Homebrew's validation package name their library without a path, so `--validate` needs `DYLD_FALLBACK_LIBRARY_PATH=/opt/homebrew/lib`; without it the loader reports `VK_ERROR_LAYER_NOT_PRESENT` (the spike prints the hint).

### 3.8 Conventions: where the SPIR-V that Metal compiles differs from what Vulkan expects

- **Clip space.** Metal's NDC has +y up, Vulkan's +y down; `zd_spirv_to_msl` does not flip anything, so the same SPIR-V drawn with a default viewport comes out upside down. **A viewport with a negative height** (`y = height, height = -height`, core since 1.1) restores Metal's picture: `vs_Copy`'s uv (`1 - p.y`), the pixel position (`SV_Position`, top-left origin in both) and the winding all come out as Metal's. The spike's passes draw that way and match Metal exactly (a pass with a uv would show a flip at once: `PS_Downscale2x2` and `ps_MulConst_Shaft` have them). The front-face winding is `CLOCKWISE` in the framebuffer, as Metal's default; the first culled draw (the G-buffer does not cull) confirms it: **not verified**.
- **Depth** is 0 to 1 in both. The G-buffer's depth is `D32_SFLOAT`; **its stencil is a separate `Stencil8` texture in Metal** (`stencilRT`, attached in the G-buffer, fog and projector passes), and Vulkan takes one depth-stencil image per rendering: the backend uses `D32_SFLOAT_S8_UINT` (supported here and on every desktop GPU; `D24_UNORM_S8_UINT` is not on Apple hardware) with a depth-aspect view for the passes that sample the depth.
- **Formats** (the Metal ones the renderer uses): `BGRA8Unorm` to `B8G8R8A8_UNORM` (the swapchain, no sRGB encode: the game applies its own ramp; the spike's swapchain is exactly this), `RGBA8Unorm`, `R8`, `RG8` and the sRGB pairs direct, `RGBA16Float` to `R16G16B16A16_SFLOAT`, `RGB10A2Unorm` to `A2B10G10R10_UNORM_PACK32`, the block formats (BC1 to BC5, with their sRGB variants) direct: every desktop driver has BC and Apple's has it through Metal (`textureCompressionBC` true here).
- **Texture arrays and cube maps:** one of each in the renderer (`MTLTextureTypeCube`, `2DArray`): direct.

### 3.9 The window, the surface and SDL

SDL3 (3.4.16, pinned in `Platform/Sdl3.cmake`) does the window, the events, the pads and the folder dialog on every OS today; its Vulkan support is a build option that the macOS build leaves off (`SDL_VULKAN`). `-DZD_VULKAN=ON` turns it on (`Sdl3.cmake`); SDL then provides `SDL_Vulkan_LoadLibrary`, `SDL_Vulkan_GetInstanceExtensions`, `SDL_Vulkan_CreateSurface` and the window flag `SDL_WINDOW_VULKAN`, and the Cocoa driver makes the Metal view and the `VK_EXT_metal_surface` surface itself. The spike does just this (and its window opened and presented with no further call). What the backend changes in the platform layer:

- **`Platform.h`**: `createMetalDevice` becomes `createGraphicsDevice` (still `void*`), `AppHandler::render(void* commandBuffer, void* pass, ...)` and `drawFrame(w, h, encode(commandBuffer, pass))` become a neutral target the backend reads (`FrameTarget`: the image, its view, format and size, and the clear), because a Vulkan `VkCommandBuffer` and an acquired swapchain image are not Metal's two pointers. A rename and a type, done while the Metal build stays identical (V1, done: `createGraphicsDevice` returns a `Render::DeviceHandle`; `Platform::FrameTarget` holds `commandBuffer` and `pass` handles, the format, the size and the clear colour, with the image and its view left to the Vulkan backend's `pass` handle).
- **a new `SdlWindow` source in `Host/Platform/Sdl`** (new, portable): the window, the loop, the events, the capture and the focus handling that `Host/Platform/MacOS/App.mm` mixes with the CAMetalLayer (570 lines; the Metal half, the layer, the drawable and the present, is roughly a third of them). The Windows and Linux folders use it; **macOS with Vulkan** (this Mac's development case) uses it too.
- **`Platform/Windows/` and `Platform/Linux/`** (new): the audio output (`AudioOutput`: WASAPI and PulseAudio or PipeWire, or SDL3's audio, which the macOS build leaves off), the folders (`executableDir`, `userDataDir`, `logDir`), `chooseFolder`, `fatalBox` (SDL's message box works), `Bench` stubs; and `TextRenderer` (2.2). [wave6-platform-layout.md](wave6-platform-layout.md) lists what a new OS folder provides.

### 3.10 How the build selects it

Today the build is Metal-only and the Metal sources are listed in `Platform/MacOS.cmake` ("a second backend would be a folder beside it and its own list"). Now:

- **`ZD_VULKAN` (this step; default OFF):** adds `zd_render_vulkan` (the backend's first files) and `zd_vulkan_spike` beside the Metal game, and builds SDL3 with Vulkan; with it off the build is the Metal build (checked, 5.5). Nothing is wired into `ZOMBI`.
- **`ZD_RENDER_BACKEND` (V1; `Metal` by default on Apple, `Vulkan` elsewhere):** one backend per build. `Host::Render::Renderer` is defined by exactly one folder (`Metal/` or `Vulkan/`), the way `Platform.h` is implemented by exactly one OS folder: no virtual interface, no run-time switch, no cost. **A Vulkan run on this Mac is a second build directory** (`-DZD_RENDER_BACKEND=Vulkan`, its own `ZOMBI.app` with `.spv` libraries and no `.metallib`), which is also how the regress runs it (6). The macOS `.metallib` chain stays as it is and stays the default for the Apple platforms.
- **The shader chain per backend** is `zd_platform_shader_library`, as the platform README says: the Vulkan version runs `glslangValidator` (or DXC later) and the finishing step, needs no SPIRV-Cross, no Metal compiler and no Xcode, and is the same function on Windows and Linux. Their compilers are the SDK's or the distribution's; on this Mac they are Homebrew's, as for Metal.

## 4. What moves out of `Metal/` instead of being copied

Copying `Metal/` into `Vulkan/` would give two sets of about 25 pass files that must change together every time a pass, a bias or a stencil value changes, with the pass order and the arithmetic the one thing the regress watches. The other way is to write the pass code **once**, against a thin layer that both APIs implement. The sizes in 2.3 say how:

1. **Neutral logic first, as moves (no code change).** `Scene.mm`, `ViewSettings.mm`, `ShadowPool.mm` and the struct headers hold no Metal; with the CPU halves of `Lights.mm` (collection, forward-light picking, culling inputs, env-light bookkeeping), `Particles.mm` (the quads, trails, effects, sprites), `Resources.mm` (which textures and materials a draw needs, the sweep) and `Shadows.mm` (levels, redraw rules, the sun's cascades) they are about **6,500 lines** that move to `Render/` (a folder per concern: `Render/Scene/`, `Render/Lights/`, `Render/Shadows/`, ...). Each move is a file move or a split that `tools/cleanup_fingerprint.py` proves changed no object code and the renders prove identical. The `id<MTLTexture>` members of `GpuMaterial` and `DrawItem`-like structs become the layer's `Texture` handle.
2. **The frame's constants out of `encodeScene`.** About 200 lines of `Renderer.mm` pack `FrameUniforms` from the view settings, the camera and the debug switches; the passes' own constants (`PostEffects`, `PostProcessing`, `AmbientOcclusionBloom`: `AoUniforms` and the like) are the same kind. They become builders that return plain structs (`FrameUniforms buildFrameUniforms(...)`), testable on their own, which both backends call.
3. **A thin GPU layer under the passes** (a `Gpu` folder in `Host/Render`): the objects the renderer makes and uses, shaped like the intersection of Metal and Vulkan 1.3, in the vocabulary of the counts in 2.3:
   - `Texture`, `Buffer`, `Sampler` (created with a usage and a format, uploaded through the layer), `Pipeline` (a graphics or compute entry: library, entry, blend, formats, specialisation values; the cache is the layer's), and `Frame` (the three frames in flight and their rings);
   - **recorded passes**: a pass is a value, `Pass{attachments with load and store, then a list of draws: pipeline, state (cull, depth, stencil, bias, viewport, scissor), bindings (textures, samplers, constants), vertex and index buffers, the draw}`, handed to `frame.submit(pass)` and executed by the backend (Metal: encode; Vulkan: infer the barriers, bind, draw). `FireRecording.*` is the precedent in this tree: a FIRe player's draw is already recorded as the calls it made and replayed by the draw. Blit and compute are passes of their own kinds.
4. **Why recorded values and not an immediate encoder interface.** The recorded stream is plain data: the Metal and the Vulkan executors read the same stream, so **two backends cannot disagree about what to draw**, only about what the GPU does with it; a text dump of the stream is an exact, GPU-independent regress (6, item 4: passes, order, state and constants, byte for byte) to run beside the pixel comparison; the barrier inference sees the whole pass ahead; and the render thread's hand-over ([render-thread.md](render-thread.md)) already moves a frame as data. The cost is one write of each draw's description (a small struct) instead of an encoder call, and the work of porting each pass file once (V3), under the rule that **the Metal output does not move**, pass by pass, with `tools/perf_bench.py` watching the CPU time (the F4 state cache of `Device.h` lives in the Metal executor, where a stream makes it easier, not harder).
5. **The cost of not doing it** is the other table row: two renderers. If the layer proves too slow to reach, the fallback is the first two points (the neutral logic shared) and a Vulkan folder of its own pass files, with the stream dump as the guard between the two; the recommendation is the layer.

## 5. The spike

### 5.1 What was built

- `engine/src/Host/Render/Vulkan/` (`zd_render_vulkan`): `FunctionTable.*` (the function table), `Context.*` (instance, device, the report), `Swapchain.*`, `Memory.*` (one allocation per resource, the VMA placeholder), `SpirvModule.*` (reading a `.spv`, the `Invariant` marking), `Vulkan.cmake`.
- `engine/src/Host/Tools/VulkanSpike/` (`zd_vulkan_spike`): `VulkanSpike.cpp` (the run), `FullScreenPass.*` (a full-screen pass from the build's SPIR-V: `vs_Copy` and a pixel entry, the three resource kinds, the baked sampler as an immutable one, the input attachment), `MetalReference.mm` (the same pass through Metal with the game's `.metallib` libraries, as `Renderer::Impl` binds one), `PixelDifference.*`, `VulkanSpike.cmake`.
- `-DZD_VULKAN=ON` in `engine/CMakeLists.txt` (off by default) builds both and turns SDL's Vulkan support on. The Metal chain did not change: the SPIR-V is already a build product.

```
cmake -S engine -B engine/build-vk -G Ninja -DZD_VULKAN=ON
ninja -C engine/build-vk zd_vulkan_spike
DYLD_FALLBACK_LIBRARY_PATH=/opt/homebrew/lib engine/build-vk/zd_vulkan_spike --build engine/build-vk --validate
```

Options: `--frames N`, `--no-window` (the offscreen passes only), `--no-metal` (no reference; the only mode off Apple), `--loader <libvulkan>`. It prints the driver, the device's features and limits, one line per check, and exits 1 when a pass could not be drawn or the layer said anything.

### 5.2 Results (2026-11-30 and 2026-12-01)

Driver: **MoltenVK 1.4.2** (Vulkan loader 1.4.363 from Homebrew, the validation layer 1.4.363) over the **Apple M4** (integrated, API 1.3.357 as requested, subgroup 32, 4 to 32). KosmicKrisp: not installed, not tested.

| Check | Result |
|---|---|
| (a) cleared frames presented (a 640 x 360 window, three swapchain images, `B8G8R8A8_UNORM`, FIFO), one read back | all 230,400 pixels are the clear colour |
| (b) `ps_DisplayGamma`, gamma 1/2.2 and 1/0.8, 640 x 360 offscreen against Metal | 0 of 230,400 pixels differ, either run |
| (b) `PS_Downscale2x2` with its baked mirrored-repeat bilinear sampler, 320 x 180 against Metal | 0 of 57,600 differ |
| (b) `ps_MulConst_Shaft`: the target read as a subpass input through dynamic rendering local read, RGBA16Float, 320 x 180 against Metal's framebuffer fetch | 0 of 57,600 differ (in half-float steps); the shader ran (the target changed) |
| (c) `PS_Downscale2x2` drawn into the swapchain image, read back, against Metal at the same size | 0 of 230,400 differ |
| Validation layer, all of the above | 0 errors, 0 warnings |
| All 116 `.spv` through `spirv-val --target-env vulkan1.3` | 116 valid |
| `markPositionInvariant` over the build's vertex stages (`--check-invariant`) | 42 of 42 have a position and are marked; the 42 patched files pass `spirv-val`; a second call on one adds nothing |
| `--no-window` (offscreen passes, no surface extension, no swapchain functions) and `--no-metal` | both run; the first draws the same four checks, the second the whole window run without the reference |

(c) was planned as "a real G-buffer draw of the Safe House if time allows". It did not fit: it needs the mesh and material upload, the vertex layouts, `GpuMaterial`'s descriptor sets and the draw's constants, which is step V4d, not a spike; the three full-screen passes use the same machinery a G-buffer draw adds to (a vertex stage, constants, textures, immutable samplers, an attachment) except vertex buffers and depth, and the G-buffer's own numbers are what the first Vulkan regress run gives.

### 5.3 What the spike found

- **A descriptor set rewritten while a frame is in flight** (the validation layer: `UPDATE_AFTER_BIND_BIT is required to update descriptors after recording`): fixed by sets and constant buffers per frame in flight (`kPassSlots`), which is the design of 3.3 and 3.4. A good argument for running the layer in every Vulkan regress run.
- **The loader and the layers on Homebrew:** the layer's manifest names its library without a path (3.7); SDL's default loader search found MoltenVK's library directly when `DYLD_LIBRARY_PATH` pointed at Homebrew (no loader, hence no layers) and the loader only through `DYLD_FALLBACK_LIBRARY_PATH` or an explicit `--loader`.
- **The Metal chain needed nothing**; the SPIR-V (`build/shaders/hlsl/<library>/<entry>.spv`) is a build product already, valid for Vulkan 1.3 as it is, and the HLSL binding macros produce Vulkan's four sets with no change.
- `zd_spirv_to_msl`'s three choices are the three things the Vulkan chain must reproduce (3.6): the invariant position, `pow`, the baked sampler.

### 5.4 What the spike does not show

- **MoltenVK runs on Metal.** It converts the same SPIR-V to MSL with SPIRV-Cross and compiles it with the same Metal compiler on the same GPU, so "0 pixels differ" says the Vulkan API usage is right (barriers, layouts, descriptors, the viewport flip, the sampler, the input attachment) and the translation is faithful; it does **not** say what an NVIDIA, AMD or Intel driver computes. Real drivers differ in: fused multiply-add and `pow`/`exp2` precision (the last bit), the `Invariant` handling (does the position come out identical between two pipelines), bilinear and anisotropic filtering (the weights' precision, the 8x pattern: 25,053 of the game's 25,482 textures ask for anisotropy), half-float rounding of render targets, `RelaxedPrecision`, the rasterisation rules of edge cases, the subgroup sizes, and the memory model (a discrete GPU's separate heaps: the spike's host-visible buffers are only valid on a unified-memory device such as this one).
- Whether MoltenVK's own Metal compile preserves invariance (it matters on this Mac as a development target): the spike draws one vertex shader, so it cannot see it; the nursery cases are the probe.
- `KosmicKrisp`, anything with `VK_EXT_swapchain_maintenance1`, resize and out-of-date handling beyond the code path (the swapchain is made once), HiDPI, full screen, the vsync option, present modes other than FIFO.

### 5.5 The Metal build with the option off, and on

No source file of the engine, the gamecode or the Metal renderer was touched: the diff outside the new folders is `engine/CMakeLists.txt` (the option and the `if(ZD_VULKAN)` include), `Platform/Sdl3.cmake` (SDL's Vulkan switch, on only with the option) and documents. **Checked (2026-12-01):** with `ZD_VULKAN=OFF`, `ZD_BIN=engine/build-vk tools/regress.sh -j 2 --renders` passes 260 of the 261 render cases against the stored baselines and shows `safehouse_navmesh` as the one that differs (2,194 pixels, at most 26 levels: the known noise of that case); the run took 21 minutes. With the option **on**, six of the nursery cases (`nursery_decals`, `nursery_water`, `nursery_jammer_light`, `nursery_jammer_light_off`, `nursery_booh_search`, `nursery_booh_scan`) pass against the baselines and their PNG files are byte for byte the off build's.

## 6. The regress for a second backend

`tools/regress.sh` renders 261 cases through `ZOMBI --screenshot`, writes `out/regress/{base,new}`, and `tools/regress_compare.py` passes an image when at most `ZD_REGRESS_PIXELS` (300) pixels differ by more than 2 levels; the text cases (headless, no renderer) compare exactly. A second backend has its own pictures, so:

1. **`--backend <name>` (metal, the default, or vulkan).** It selects the build directory (`ZD_BIN` becomes `engine/build-<backend>` unless given: the backend is a build-time choice, 3.10), and the output and baseline folders (`out/regress/new-vulkan`, `out/regress/base-vulkan`; `base` stays Metal's, untouched). `--update --backend vulkan` writes only the Vulkan baselines and is refused without `--allow-failing` as ever. The text cases run once, on the Metal build (they do not draw); a backend run does `--renders` only.
2. **Two comparisons, both reported.** (i) Against the backend's own baselines, with the existing rule (a drift guard: a change to the Vulkan code that moves pixels). (ii) Against **the Metal baselines**, with a tolerance that is per case: a tolerance table, a CSV in `tools` with the columns case, backend, pixels and levels with a default row; the Vulkan-on-Metal run (MoltenVK here) is held to the existing 300 pixels and 2 levels, because the spike measures 0 and any more is a bug in the backend; a run on real Windows or Linux hardware starts at the default and is relaxed **per case, with the case's number written down** (a case whose bloom or anisotropic filtering differs by a fixed amount, not a global loosening). `regress_compare.py` gains `--levels N` (today the 2 is a constant) and `--tolerance <file>`.
3. **The validation layer runs in every Vulkan regress run** (a debug switch of the Vulkan build, named when it is built) and a message is a failure: the spike shows it finds real errors.
4. **An exact comparison beside the pixels.** If section 4's recorded pass stream is built, a debug switch (named when it is built) that dumps the stream per frame as text (passes, order, pipelines, state, constants) is compared **byte for byte between backends**, which no GPU arithmetic touches; a case that differs in pixels but not in the stream is a driver difference, one that differs in the stream is a backend bug. This is the strongest guard against the two backends drifting and costs one text file a case.
5. **What each case costs.** A Vulkan `--renders` run costs what the Metal one does (21 minutes at `-j 2`, 5.5) and runs after it (one GPU).

## 7. The plan, in agent-sized steps

Sizes: S one agent round, M two or three, L four or more. "Baselines" is what the step may move; the Metal ones never.

| Step | What | Metal baselines | Cost | Risk |
|---|---|---|---|---|
| **V0 (done)** | This document and the spike | untouched | S | none |
| **V1 Seams (done 2026-12-07)** | `createMetalDevice` to `createGraphicsDevice`; `kColorFormat` and `kDepthFormat` as a `PixelFormat` the backends map; `FrameTarget` in `Platform.h`; `ZD_RENDER_BACKEND`; `Overlay`'s texture as a handle; the size checks of `FrameUniforms`, `DrawUniforms`, `GpuLight` | identical (fingerprint, then renders) | S to M | the render thread's hand-over reads these types |
| **V2 Neutral logic out** | The moves of 4, item 1, and the constants builders of its item 2 (`Scene`, `ViewSettings`, `ShadowPool`, the CPU halves of `Lights`, `Particles`, `Resources`, `Shadows`, `FrameUniforms`), a folder per concern with READMEs | identical | M (several rounds in parallel on disjoint files) | merge conflicts in `RendererImpl.h`: members are never moved, only the heading before them |
| **V3 The GPU layer** | a `Gpu` folder in `Host/Render` and the Metal executor; the passes ported one at a time from the post chain (the easiest, full-screen) to the G-buffer last; the stream dump | identical per pass, `tools/perf_bench.py` within noise | L | the CPU cost of recording; the F4 state cache moves into the executor |
| **V4a Vulkan foundation** | Instance, device, swapchain, frames in flight, VMA, the staging and constant rings, the barrier tracker, shader loading with the finishing step (`Invariant`, `Pow`, samplers, subgroup size), the pipeline cache | none (new folder) | M | VMA's pinned hash (fetched when this step starts); the spike's code is promoted |
| **V4b Full-screen and post passes** | The post chain, the display passes, the border, bloom and DOF, the shaft composite (local read, then the copy fallback) | first Vulkan baselines | M | per-pass differences against Metal on real hardware |
| **V4c Targets and lighting** | The G-buffer (D32S8), the deferred lights and the culling kernel (subgroup 32), shadow maps, the sun, shafts, fog, sky, smog | Vulkan baselines | L | invariance (the nursery cases), the stencil's combined image |
| **V4d Materials and forward** | The G-buffer's draw of items, the material descriptor sets, skinning, forward, refraction, particles, trails, GPU sprites, projectors | Vulkan baselines | L | the 3,386 binds a frame; per-material set cost |
| **V4e UI and the rest** | FIRe's HUD (the six constants as specialisation), STR, Bink planes, the debug draws, the benchmark's counters, `renderToPng` and the capture | Vulkan baselines | M | FIRe's half precision |
| **V5 Platform** | a new `SdlWindow` source in `Host/Platform/Sdl`; `Platform/Windows/` and `Platform/Linux/` (audio, folders, text renderer); macOS-with-Vulkan | none | M to L | audio and the text rasteriser are new code per OS |
| **V6 Regress** | `--backend`, the tolerance file, `--levels`, the validation switch, the stream dump comparison; baselines for the MoltenVK run and the first Windows or Linux run | Vulkan only | S to M | tolerance is a judgement; per-case, written down |
| **V7 Windows and Linux builds** | The Vulkan shader chain without Homebrew (the SDK's glslang), the CI-less build line, vendored headers; a tester's checklist (9) | Vulkan only | M | the user has only a Mac: needs a tester |

V1 and V2 are worth doing for their own sake (they shrink `Metal/` and make the neutral logic testable) and change nothing for Metal. V3 is the large step and the one to judge after V2: if the GPU layer is not worth it, the fallback of 4, item 5, is available at no loss. V4a can start in parallel with V2.

## 8. Risks

1. **The Metal output moving in V3.** The layer sits between 20,000 lines and the pixels. Mitigation: one pass at a time, the recorded stream dumped before and after, the renders and the object-code fingerprint of the files that did not change, `tools/perf_bench.py` for the CPU cost.
2. **Tolerance on real hardware.** Section 5.4; per-case numbers, never a global loosening ([fidelity.md](../fidelity.md): the Metal baselines are the reference, and a Windows or Linux difference is a driver's, written down).
3. **Position invariance and the last bit** (3.6, [shader-rewrite.md](shader-rewrite.md) 4): proved only by the full renderer's cases on a real GPU.
4. **A real driver without `dynamicRenderingLocalRead` or with subgroup 32 out of range:** the two fallbacks exist (copy and blend; the shared-memory kernel) and are variants of the HLSL, built once.
5. **Per-material descriptor sets** (3,386 binds a frame): one set a material, made when the material is; the memory of the pools is the cost, measured in V4d.
6. **MoltenVK is deprecated by Khronos** (the user's note): it is a development target here, not a shipped one; KosmicKrisp is the successor and the spike's `driver` line says which driver ran. A bug that appears only on a layered driver is looked for on the other before it is fixed in the backend.
7. **The text overlay's rasteriser per OS** (2.2): not Vulkan work, but it blocks a usable Windows or Linux build.
8. **Shader toolchain installs:** `glslang` today from Homebrew; the Vulkan chain needs no more than that on any OS ([shader-rewrite.md](shader-rewrite.md) 5, question 4 stays the user's).

## 9. Not verified, and what a Windows or Linux tester must check

Not verified here (no device but this one): everything that depends on a real NVIDIA, AMD or Intel driver: the pixel difference (any), the `Invariant` effect, `dynamicRenderingLocalRead` on those drivers, a subgroup range without 32, `shaderFloat16`, the alignment limits (`minUniformBufferOffsetAlignment`, `bufferImageGranularity`, `optimalBufferCopyOffsetAlignment`), present modes and full screen, discrete-GPU memory (staging, `DEVICE_LOCAL` heaps, the budget), and the fetch of Vulkan-Headers and VMA at their pins; KosmicKrisp in any form; the performance of anything (the spike times nothing).

What a tester with Windows or Linux runs, in this order, once V0 is built there:

1. `zd_vulkan_spike --validate --no-metal`: the `driver` and `device` lines name the driver and the device; the passes must draw and the layer must say nothing. Report the whole output.
2. Compare the three offscreen passes' pictures with this Mac's (`--no-metal` skips the reference; the picture, the same bytes, can be written by the Mac and the tester's difference computed: a small addition to the spike when the first real-hardware run is wanted).
3. The device lines: subgroup range, `dynamicRenderingLocalRead`, `shaderFloat16`, `D32_SFLOAT_S8_UINT`, the memory heaps (`vulkaninfo --summary` and the spike's limits line).
4. Then, as the steps land: the Vulkan regress with the tolerance file, the nursery cases for invariance, a play session at 1080p and 4K for the swapchain and the frame pacing.

Files changed or added by this step: `engine/CMakeLists.txt` (the option), `engine/src/Host/Platform/Sdl3.cmake` (SDL's Vulkan on with the option), `engine/src/Host/Render/Vulkan/`, `engine/src/Host/Tools/VulkanSpike/`, this document and the doc lines that point to it. Nothing else of the engine changed.
