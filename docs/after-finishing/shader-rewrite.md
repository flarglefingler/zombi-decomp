# Rewriting the shaders in HLSL (design and spike, 2026-11-25)

> **Status 2026-11-25: step 1 (Foundation) is done** (section 3.5): the user's answers to section 5 were *before the `pc-base` freeze as cleanup with identical output* (1), *route a, DXC later* (2, 3), *Homebrew for the compilers, documented in `docs/engine.md`* (4), *the Metal source of a library deleted when its HLSL arrives* (6), and the overlay's text shader and the framebuffer-fetch question left for later steps (7, 8). The six spike libraries are the shaders now: `engine/shaders/<dir>/<name>.hlsl` beside where their `.metal` was (deleted), `engine/shaders/Shaders.cmake` with `zd_shader_library`, `src/Host/Platform/MacOS/MetalShaders.cmake` for the macOS chain, `src/Host/Tools/SpirvToMsl` for `zd_spirv_to_msl`; the `ZD_HLSL_SPIKE` switch and the spike's `hlsl` tree are gone. What the check showed is in 3.5. Steps 2 to 6 are open; the text below keeps the design and spike as written, and where it speaks of the spike's files (2.2, 3.1, section 6) the status notes say where they are now.

The renderer's shaders are hand-written Metal today. This plan moves them to HLSL, compiled at build time, so that a later Windows or Linux port needs no shader rewrite. This file is the **design** and the **result of a small spike**; it is not the rewrite. Like the other plans in this folder ([README](README.md)) it is a project design, not a statement about the original game, and none of it is built for the faithful milestone unless the user says so (question 1 in section 5).

The reader does not need to know the code. A few words first:

- A **shader** is a small program the graphics card runs: one per kind of surface or screen effect (a wall, the lighting of the whole screen, a blur). Ours live in `engine/shaders` and are written in **Metal Shading Language** (MSL), which only Apple's GPUs understand.
- **HLSL** is the shader language of Windows and Xbox, and the language the original game's shaders (`.fx` files) were written in. Other graphics systems (Vulkan on Linux, Direct3D 12 on Windows) can be fed from it with the right tools.
- **SPIR-V** is Vulkan's shader format: a compiled, GPU-neutral form. Tools exist that turn HLSL into SPIR-V, and SPIR-V into MSL, which is how a shader written once can run on a Mac as well.
- The **oracle** is the project's render regression (`tools/regress.sh --renders`, 260 cases): Metal is the reference backend, and a rewrite is right when those pictures come out the same.

Our shaders are **not** copies of the original's `.fx` files, and the rewrite must not turn them into copies: the originals are the player's own files and are never committed ([fidelity.md](../fidelity.md)). The HLSL we write is the HLSL translation of our own Metal source, which already follows the originals' names, constants and maths. [shader-audit.md](../formats/shader-audit.md) says how each Metal file relates to the originals.

**The answer in five lines.** (1) Write the shaders in HLSL, in place of the `.metal` files, with the same names and layout. (2) Build them with glslang to SPIR-V, then a small tool of ours over SPIRV-Cross to Metal, then Apple's `metal`: the spike ran six libraries (BasicRabbids, the lighting pass, the light-culling kernel, FIRe, the full-screen vertex stage, a ground material) this way and all 260 render cases pass, 99 bit for bit, none off by more than 5 levels in more than 129 pixels. (3) The same SPIR-V is valid for Vulkan, and gives HLSL for Direct3D; DXC (an install) would be the better front end later and brings real `half`. (4) Two traps were found by the renders and fixed: the skinned position's last bit (write sums of products as `mad`) and `pow` (SPIRV-Cross writes `powr`). (5) Nothing needs installing to continue; section 5 has the eight questions.

## 1. What is there (inventory, 2026-11-25)

39 `.metal` files (3,736 lines) and 16 headers (614 lines) under `engine/shaders`: **108 entry points** (41 vertex stages, 64 pixel stages, 3 compute kernels). Each `.metal` is its own library, `shaders/<dir>/<name>.metallib` in the app's Resources, built with `xcrun metal -c -fpreserve-invariance` and loaded by `fn("<dir>/<name>", "<entry>")` in `Render/Metal/Device.mm` (the whole 39-file build takes about 5 s on this machine, 2 jobs). One more shader is **not** in that folder: the status overlay's text shader is a Metal source string inside `Host/Overlay/MacOS/TextRenderer.mm`, compiled at run time on first use.

The shaders use almost no compile-time variants. The original game compiles one shader per set of `USE_*` defines (the PC cache has 1,838 of them); ours keep one shader per pass and branch on flags in the per-draw constants (`DrawUniforms.features`...). The only real variants are the six function constants of the HUD's FIRe shaders. So the port needs no "defines generator" to start with.

### 1.1 The files

(The first six libraries of the spike, `core/utils.hlsl`, `lighting/deferredLight.hlsl`, `zd/lighting/lightCulling.hlsl`, `material/G0/basic_Rendering.hlsl`, `material/basicOpaque.hlsl` and `rabbids/basic.hlsl`, are HLSL since step 1; the line counts and the hard parts are those of their Metal originals.)

"Drawn by" is the pass; the hard parts are explained in 1.2.

| File | Lines | Entry points (v / p / k) | Drawn by | Hard parts |
|---|---|---|---|---|
| `core/utils.hlsl` | 56 | 3 / 2 / 0 | `vs_Copy` is the vertex stage of **every** full-screen pass; the shaft composite; the texture projectors' stencil volumes | framebuffer fetch, packed positions, MRT |
| `core/fog.metal` | 16 | 0 / 1 / 0 | the fog pass | depth texture read, discard |
| `core/textureProjection.metal` | 66 | 1 / 1 / 0 | texture projectors into the G-buffer (`Projectors.mm`) | depth read |
| `core/bink.metal` | 61 | 2 / 2 / 0 | Bink video and boot image (`UserInterface.mm`) | none |
| `editor/picking_Rendering` | 14 | 0 / 1 / 0 | `ZD_PICK` (debug) | storage-buffer atomic from a pixel stage, early depth test |
| `lighting/deferredLight` | 231 | 0 / 1 / 0 | the lighting pass: every light in one full-screen draw | arrays of textures (10 cubes, 8 masks), depth array with compare sampler, bit scan, buffer pointers |
| `lighting/ambientOcclusion` | 121 | 0 / 5 / 0 | AO passes (retail never draws them; the apply is in the lighting pass) | depth read |
| `lighting/environmentLight` | 71 | 0 / 2 / 0 | environment-map filtering | cube textures |
| `lighting/lensFlare` | 79 | 2 / 2 / 0 | flare quads and the occlusion-query draw | atomic in a pixel stage, early depth test |
| `lighting/lightShaft` | 104 | 1 / 2 / 0 | volumetric shafts | depth array compare |
| `lighting/shadowFiltering` | 26 | 0 / 1 / 0 | the sun's screen shadow mask | depth read |
| `lighting/shadowMap` | 95 | 5 / 1 / 0 | spot and sun shadow depth passes (depth bias is host state) | skinned vertex stage, discard |
| `material/G0/basic_Rendering` | 81 | 2 / 1 / 0 | FIRe, the HUD's Flash player | 6 function constants (two of them optional vertex inputs), `half` |
| `material/GPUSprite` | 225 | 1 / 1 / 0 | GPU sprite packs (forward) | invariant position, packed positions |
| `material/ProjectorMaterial` | 239 | 2 / 1 / 0 | `K3D_material_Projector`, the zombies' wounds | invariant position |
| `material/basicOpaque` | 68 | 1 / 1 / 0 | ground and level-design G-buffer | invariant position, inline sampler |
| `material/crackDirt` | 52 | 0 / 1 / 0 | decals (vertex stage is `rabbids/basic.hlsl`'s) | pixel stage reads `rabbids/basic.hlsl`'s vertex output by name |
| `material/selfIllumOpaque` | 30 | 1 / 1 / 0 | the CCTV screens | invariant position |
| `material/skyMat` | 76 | 1 / 1 / 0 | skies | invariant position |
| `material/str_text` | 38 | 1 / 1 / 0 | STR 2D text | none |
| `material/vertexTransparency` | 96 | 3 / 2 / 0 | vertex-transparency materials, trails | invariant position, byte vertex data |
| `postprocess/LDRBloom_3DPass` | 105 | 3 / 3 / 0 | LDR bloom and the post-process mask | framebuffer fetch (2 pixel stages), invariant position |
| `postprocess/hdr_Rendering` | 45 | 0 / 1 / 0 | final scene | none |
| `postprocess/postprocess_main` | 274 | 0 / 8 / 0 | the post chain (DOF, zoom blur, edge smoothing, grade...) | `half` (zoom blur), inline sampler, depth read |
| `postprocess/postprocess_bloom`, `_downscale`, `_utils` | 25, 15, 21 | 0 / 1 each | bloom bright pass, downscale, log blur | inline sampler (downscale) |
| `postprocess/refraction_3DPass` | 101 | 2 / 1 / 0 | refraction | invariant position |
| `rabbids/basic.hlsl` | 344 | 4 / 3 / 0 | BasicRabbids: G-buffer, forward, skinned | invariant position, inline samplers (lightmaps), cube textures |
| `rabbids/SfxMat.metal` | 606 | 4 / 5 / 0 | SplashRabbids: forward, refraction, z-only | invariant position, cube textures |
| `rabbids/smog.metal` | 79 | 1 / 2 / 0 | smog volumes | front-face flag, depth read |
| `zd/core/border`, `display_view`, `gamma` | 13, 29, 26 | 0 / 1-2 | window border, picture in picture, display gamma | inline sampler (`display_view`) |
| `zd/core/gbufferDepth` | 25 | 0 / 1 / 0 | G-buffer depth with draw depth ranges undone | **pixel stage writes depth** |
| `zd/debug/collision` | 35 | 1 / 1 / 0 | `ZD_SHOW_COLLISION` overlay | invariant position, byte vertex data |
| `zd/lighting/environmentLight` | 15 | 0 / 1 / 0 | packs an environment capture's faces | none |
| `zd/lighting/lensFlare` | 50 | 0 / 0 / 2 | the flares' eased visibility, the restored lens dirt | compute, texture **write** |
| `zd/lighting/lightCulling` | 83 | 0 / 0 / 1 | tiled light culling for the lighting pass | compute, **SIMD-group ballot, min and max**, threadgroup atomics |

### 1.2 The features that are hard to move

| Feature | Where | What a port has to do |
|---|---|---|
| **Position invariance** (`[[position, invariant]]` and `-fpreserve-invariance`, the game's `ISOLATE`) | every vertex stage that feeds a depth test against another shader's depth: `rabbids/basic.hlsl`, `SfxMat`, `basicOpaque`, `GPUSprite`, `ProjectorMaterial`, `selfIllumOpaque`, `skyMat`, `vertexTransparency`, `LDRBloom`, `refraction`, `collision` | The engine's own note ([engine.md](../engine.md), Transforms and depth): an object's layers go through different shaders and test LESSEQUAL against the first layer's depth, so the same geometry must give the same depth bit for bit. HLSL has no `invariant` keyword in glslang; see section 2.3. |
| **Framebuffer fetch** (a pixel stage reads the colour already in the target: `[[color(0)]]` as an input) | `ps_MulConst_Shaft` (the shaft composite), `ps_RenderBloom3D`, `ps_LdrBloomComposite` | Metal and Vulkan (subpass input) can; Direct3D 12 cannot. Two of the three are a plain additive blend (One / One) a backend can do in fixed-function; the shaft composite scales by the packed range and cannot. |
| **Inline samplers** (`constexpr sampler` inside a shader) | 14 uses in `precompLighting.h` (the lightmap and RNM samplers, used by every G-buffer shader), `postprocess_main`, `postprocess_downscale`, `display_view` | HLSL has none. The sampler state must live somewhere a backend can read it: the spike writes it once, in a comment line above the declaration (2.2). |
| **Arrays of textures** | `deferredLight`: 10 environment cubes, 8 spot masks, indexed by a per-light value | Vulkan and D3D12 need them declared as descriptor arrays with non-uniform indexing; SDL_GPU, as far as I know, has no such arrays (not checked here). |
| **Depth textures and compare samplers** | `deferredLight`, `lightShaft`, the shadow helpers, many plain depth reads | `Texture2D<float>` with `SamplerComparisonState`; the compare function is sampler state on the host. Works (2.2). |
| **Compute with SIMD-group operations and threadgroup atomics** | `cs_cull_lights` | HLSL wave intrinsics. The mask word is 32 lanes wide, which is Apple's SIMD width; on a GPU with 64 or 16 lanes the word has to be built another way (a risk, section 4). |
| **Atomics from a pixel stage, early depth test** | `PS_Picking`, `PS_LensFlare_OcclQuery` | HLSL `InterlockedOr` on a UAV and `[earlydepthstencil]`; D3D12 and Vulkan support both. |
| **Function constants** | the six FIRe constants (`FIRE_USE_TEX`, ..., `TEX_IN_BC4`), two of which switch a vertex input on and off | Vulkan specialisation constants map to them; **Direct3D 12 has no equivalent**, so there each used combination is compiled as its own shader (the original does exactly that). |
| **Half precision** | FIRe's pixel stage, the zoom blur | See 2.3. Two files. |
| **Pixel stage writes depth** | `fs_gbuffer_depth` | `SV_Depth`. Fine. |
| **Packed vertex data** (`packed_float3`, `uchar4`, buffer pointers `constant T*`) | stencil volumes, skinned and debug vertex stages | Read as bytes or typed buffers in HLSL; the spike does it with `ByteAddressBuffer`. |
| **Interface between shaders by name** | Metal matches a vertex stage's outputs to the pixel stage's inputs by member name when no attribute is given; the shaders do that | SPIR-V matches by location number. Only a problem while some shaders are HLSL and some Metal (2.2). |
| Not used anywhere | tessellation, geometry shaders, argument buffers, raster-order groups, indirect command buffers, ray tracing | nothing to port |

Blend states, depth tests, the shadow maps' depth bias, cull modes, the occlusion-query counting and the stencil states are **not in the shaders**: they are Metal calls in `Render/Metal/*.mm`, so the shader rewrite does not touch them and a second backend must provide its own (the wave 6 plan, [wave6-platform-layout.md](wave6-platform-layout.md)).

## 2. The toolchain, compared, with a spike

### 2.1 The routes

| | Route | Tools | Installed here? | What it gives | What it lacks |
|---|---|---|---|---|---|
| **a** | HLSL, glslang, SPIR-V, SPIRV-Cross, `metal`, `metallib` | `glslangValidator`, `spirv-cross` (its CLI, or its C library), Apple's `metal` | **yes** (Homebrew: glslang 16.6.0, SPIRV-Cross 1.4.363, SPIRV-Tools 2026.3) | The route the spike runs. One SPIR-V file per entry point is valid for Vulkan 1.1 (`spirv-val` passes all 19 spike files) and goes to HLSL for Direct3D through `spirv-cross --hlsl` (checked: the lighting pass, the culling kernel and a vertex stage translate). | glslang's HLSL front end is old and frozen (no HLSL 2021, incomplete 16-bit types); the CLI of SPIRV-Cross cannot do the three things in 2.3 (invariant position, inline samplers, the `pow` spelling). |
| **b1** | GLSL, glslang, SPIR-V, SPIRV-Cross | `qsb` (Qt Shader Baker 6.11, Homebrew `qtshadertools`) | yes | Takes Vulkan GLSL and writes SPIR-V, MSL and HLSL into one `.qsb` file (checked on a small shader). GLSL has `invariant` and inline-free sampler binding natively. | Not HLSL (checked: it refuses `.hlsl`), so it does not meet the wish; it is the same two libraries inside a Qt wrapper and adds Qt as a dependency. Listed only because it is already on this machine. |
| **b2** | HLSL to Metal through the SPIR-V layer, per backend | the same tools plus `spirv-cross --hlsl`, `spirv-val`, `spirv-opt` | yes | The Windows and Linux halves of route a (SPIR-V as is for Vulkan; HLSL out of SPIRV-Cross for Direct3D, which then needs Microsoft's compiler on Windows). | Nothing new on this Mac; the Direct3D half could not be run here (no `dxc`, no `fxc`). |
| **c1** | DXC | Microsoft's DirectXShaderCompiler (`dxc`), plus SPIRV-Cross | **no** | The maintained HLSL front end: HLSL 2021, shader model 6, real `half` (`-enable-16bit-types`), `[[vk::...]]` attributes, `-spirv` for Vulkan and **DXIL for Direct3D 12 straight from the same source**. Replaces glslang in route a; the rest is unchanged. | An install (binaries from the DirectXShaderCompiler releases, or the LunarG Vulkan SDK, which ships it with glslang, SPIRV-Cross and Slang, from memory). |
| **c2** | Slang | `slangc` (Khronos project, from NVIDIA) | no | Reads HLSL (mostly as is) and writes MSL, SPIR-V, DXIL (through DXC), HLSL, GLSL directly: no SPIRV-Cross step, one tool for all backends, a reflection API, modules. | An install; its own dialect, so a source file that must also compile with DXC needs care; invariance and `pow` behaviour of its MSL output are untested. |
| **c3** | SDL_shadercross | the SDL project's tool and library | no | HLSL (through DXC) to DXBC, DXIL, SPIR-V, MSL or metallib in one command, built to feed SDL_GPU. Natural if the project picks SDL_GPU as its second backend (the wave 6 note leaves that open). | A build from source with DXC and SPIRV-Cross as dependencies; SDL_GPU's own rules for descriptor sets (not checked here). |
| **c4** | Apple's Metal Shader Converter | Apple's tool, a free download | no | Turns DXIL (from DXC) into a Metal library without MSL text, built for Direct3D ports. | It wants a Direct3D-shaped binding model (root signature, descriptor tables) in the Metal backend; that is the opposite of the current Metal backend. Not recommended. |

How the **build** would call each (CMake custom commands, one chain per entry point, all in one function `zd_shader_library(<name> ENTRIES ...)` so that the call sites do not change when the tool does):

- a: `glslangValidator -D -V --target-env vulkan1.1 -e <entry> -S <stage> -I <include dir> -o x.spv file.hlsl`, then our `zd_spirv_to_msl x.spv x.metal`, then `xcrun metal -c -fpreserve-invariance x.metal -o x.air`, then `xcrun metallib *.air -o <name>.metallib`. This was the spike's cmake file; it is now `zd_platform_shader_library` in `src/Host/Platform/MacOS/MetalShaders.cmake`, called through `zd_shader_library` in `engine/shaders/Shaders.cmake`.
- c1 instead of glslang: `dxc -spirv -fspv-target-env=vulkan1.1 -T ps_6_6 -E <entry> -I <dir> -Fo x.spv file.hlsl`; for Direct3D 12: `dxc -T ps_6_6 -E <entry> -I <dir> -Fo x.dxil file.hlsl`.
- c2: `slangc file.hlsl -entry <entry> -stage <stage> -target metal -o x.metal` (or `-target spirv`).
- c3: `shadercross file.hlsl -s HLSL -d MSL -t <stage> -e <entry> -o x.msl`.
- Per OS: `Platform/MacOS.cmake` selects the Metal chain (SPIR-V, MSL, `metallib`); a Windows file selects DXC to DXIL (and optionally SPIR-V); a Linux file selects SPIR-V only. The shared part is the HLSL and the entry-point table.

### 2.2 The spike

What was built (default **off**: `-DZD_HLSL_SPIKE=ON` turned it on; the build with it off was unchanged and its objects were not touched). *Since step 1 this is the shaders' real layout: the switch is gone, the spike's `hlsl` tree was moved into place as 3.1 says (the `.hlsl` and `.hlsli` beside the `.metal`/`.h` they follow, the tool into `Host/Tools/SpirvToMsl`, the cmake into `Shaders.cmake` and `MetalShaders.cmake`, the nine lines of `CMakeLists.txt` into one `include`), and the six `.metal` files were deleted.*

- The spike's `hlsl` tree: the HLSL of **six libraries**, 1,196 lines with their includes: `core/utils.hlsl` (the full-screen vertex stage, the shaft composite with framebuffer fetch, the stencil volumes, the null pixel stage), `lighting/deferredLight` (the lighting pass), `zd/lighting/lightCulling` (the compute kernel), `material/G0/basic_Rendering` (FIRe with its six constants), `material/basicOpaque` (a G-buffer vertex and pixel pair), and `rabbids/basic.hlsl` (BasicRabbids: G-buffer, alpha test, forward, skinned: 7 entry points and the files under `include/` that it shares). The folder follows `engine/shaders`'s own layout; the headers are `.hlsli` with the names of the `.h` they follow.
- The spike's cmake file: the build rule (above) and the list of libraries (now `engine/shaders/Shaders.cmake` and `src/Host/Platform/MacOS/MetalShaders.cmake`). `engine/CMakeLists.txt` had a nine-line block: the option, the include, and a skip of the `.metal` of any library the HLSL provides (now one `include`).
- `src/Host/Tools/SpirvToMsl/SpirvToMsl.c` (`zd_spirv_to_msl`; the spike's `spirv_to_msl.c`): **a 175-line program** over SPIRV-Cross's C library (`libspirv-cross-c.a`, installed with Homebrew's `spirv-cross`; built by the same CMake file). Its job is what the command line cannot do: (1) mark the clip-space position invariant, the Metal spelling of the game's `ISOLATE`; (2) bake a sampler's state into the shader as a `constexpr sampler`, from a line `//zd:sampler s14 filter=linear mip=nearest address=clamp_to_edge` above the declaration in the HLSL (the one place a sampler's state is written; a Vulkan or Direct3D backend would read the same line to make a static sampler); (3) keep the pixel stages that are still Metal working (`--by-name`, below); (4) write `pow` as `pow` (2.3).

The binding convention the HLSL uses (and every backend would): the register is the Metal slot the renderer already binds, and the **register space is the kind of resource**: `space0` buffers (`b`, `t` and `u` registers share Metal's `buffer(N)` numbering), `space1` textures, `space2` samplers. So `register(t3, space1)` is `texture(3)` and `register(s1, space2)` is `sampler(1)`; no host code changed. In Vulkan terms that is three descriptor sets; in Direct3D 12 three tables. `--msl-decoration-binding` turns the numbers into Metal slots.

Specialisation constants are spelled `[[vk::constant_id(N)]] const bool NAME = false;` and come out as `[[function_constant(N)]]` at the same index, so `UserInterface.mm` sets them as it did.

| Feature | HLSL spelling | Result |
|---|---|---|
| Light buffer, tile masks | `StructuredBuffer<GpuLight>`, `StructuredBuffer<uint>` | works, struct layout identical (160-byte `GpuLight`); read as `device` rather than `constant` memory |
| Arrays of textures | `TextureCube envMaps[10]`, `Texture2D spotMasks[8]` | `array<texturecube<float>, 10>` at the same slots; the lighting pass renders identically |
| Depth array with compare | `Texture2DArray<float>` + `SamplerComparisonState`, `SampleCmp` | `sample_compare` through a `depth2d_array` cast; compare function stays the host's sampler state |
| Depth read | `Texture2D<float>.Load` | `texture2d<float>` bound to the depth texture; Metal accepts it (no error; the Metal API validation layer was not switched on) |
| Bit scan and count | `firstbitlow`, `countbits` | work |
| Compute: SIMD-group ballot, min and max, threadgroup atomics | `WaveActiveBallot`, `WaveActiveMin/Max`, `groupshared` + `InterlockedMin/Max` | `simd_ballot`, `simd_min/max`, `atomic_fetch_min/max_explicit`; `cs_cull_lights` produces the same tile masks (the lighting pass that reads them renders identically) |
| Framebuffer fetch | `[[vk::input_attachment_index(0)]] SubpassInput<float4>` | `float4 scene [[color(0)]]` with `--msl-framebuffer-fetch` |
| Position invariant | set by `zd_spirv_to_msl` | `[[position, invariant]]`, and `M * v` compiles from `mul(M, v)` as the same single expression the hand-written shader has |
| Function constants incl. optional vertex inputs | `[[vk::constant_id]]` | work; the two optional inputs are always declared, and Metal accepts a vertex descriptor that leaves one out |
| Inline samplers | `//zd:sampler` + a plain `SamplerState` | `constexpr sampler kLightmapSampler(filter::linear, mip_filter::nearest);` identical to the hand-written one |
| Skinned vertex inputs | `uint4 : BLENDINDICES` for four bytes | accepted by a vertex descriptor that says `UChar4` |
| Packed positions | `ByteAddressBuffer` + `Load3` | works (a `StructuredBuffer<float3>` would be 16 bytes a vertex in some layouts) |

### 2.3 What did not come out right, and what was done

1. **Invariance and fused multiply-add.** glslang has no `invariant` keyword for HLSL (it rejects it), and SPIR-V's `Invariant` decoration is what makes SPIRV-Cross write `[[position, invariant]]`. HLSL's `precise` becomes `NoContraction`, which SPIRV-Cross answers with an explicit chain of `fma` calls instead of a matrix product: consistent among shaders built the same way, but not the same bits as today's Metal. The spike therefore sets `Invariant` in `zd_spirv_to_msl` (through SPIRV-Cross's API, not a text patch), and the plain `M * v` of the position then compiles from `mul(M, v)` as the same single expression the hand-written shader has. That was enough for the unskinned vertex stages. **The skinned one was not**, and this is the finding that matters most. A first run of the spike moved 12 of the 260 cases past the regression's limit (up to 52,749 pixels, up to 174 levels: every zombie with blood on it, the bat, the grenade, the virucide scanner): the HLSL `GM_vs_Main_Skinning` computes the skinned position one last bit differently from the Metal `FW_vs_Main_Skinning`-style shaders that still draw the same zombie (`SfxMat`), so the blood decals, which draw through `GM_vs_Main_Skinning` with no depth bias, lost the depth test against the body in places. The cause: the hand-written shader writes `skin += weight * m` in one expression and Metal fuses it into a multiply-add (21 `fmuladd` in the compiled function); SPIRV-Cross spells a sum of products as several statements, which Metal does not fuse (14 `fmuladd` and 11 separate adds). Found by swapping one entry point at a time between the Metal and HLSL libraries (only the skinned G-buffer vertex stage reproduced it), fixed by writing the sum with HLSL's `mad` (`OpGeom.hlsli`), after which the same cases are back to the Metal build's own noise. **Every sum of products that feeds a position must be written as `mad` where the Metal source is fused**, and a cheap check exists: compile the generated MSL to LLVM text (`xcrun metal -S -emit-llvm`) and compare the count of `llvm.fmuladd` with the hand-written function's.
2. **`pow`.** SPIR-V's `Pow` has no defined result for a zero base and a zero exponent, and SPIRV-Cross spells it `powr`; Metal's `pow` (what the hand-written shaders call) gives 1. The forward pass of BasicRabbids hit exactly that: a draw whose specular power is 0 had its specular term drop to nothing, and the nurse's hair in `nursery_booh_search` went dark in 43,653 pixels (up to 44 levels). Found by swapping one entry point at a time between the Metal and the HLSL libraries, fixed by writing `pow` back, then 0 pixels. This is a **class** of risk, not one bug: every function SPIRV-Cross spells differently from the call the Metal shader made (`pow` became `powr`; `clamp`, `max`, `normalize` became their `fast::` forms, which are what Metal picks by default here) is a place to check. The render regression found it; nothing else would have.
3. **Half precision.** The only `half` code is FIRe's pixel stage and the zoom blur. glslang's HLSL parser does not implement `Texture2D<half4>` and rejects `half` expressions that mix scalars and vectors; `min16float` is accepted but SPIRV-Cross writes it as 32-bit `float`. The spike keeps `min16float`: FIRe's 8-bit output then differs from the half-precision Metal result by at most 5 levels, in 129 pixels of the three cursor cases (2.4). DXC (route c1) implements real 16-bit types.
4. **Inline samplers** (above): the CLI of SPIRV-Cross has no way to say it; the C API does. Without it the lightmap sampler would have to be created and bound by the host for every draw that lights from a lightmap.
5. **The interface between a vertex and a pixel stage.** Metal matches them by member name; SPIRV-Cross numbers them (`[[user(locn0)]]`). While some shaders are HLSL and others Metal, the two do not link (a pipeline fails to build). The spike's `--by-name` option writes the attributes off and renames the interface variables to the Metal structs' member names, for the few stages that meet a Metal one (`vs_Copy` and every full-screen pixel stage, `GM_vs_Main` and `ps_CrackDirt_GBufferMonoPass`). It is only needed during a migration; a library whose both stages are HLSL needs nothing.
6. **Division by a constant** became a multiplication by its reciprocal in the generated code (`x / 4.0` to `x * 0.25`); exact for powers of two, not in general. Not a problem seen in the spike; a risk for the maths that must match the original bit for bit (the RNM weights, the light-buffer scale), which a golden check should cover.
7. **`StructuredBuffer` is `device`, not `constant` memory** in the generated MSL. No visible effect; Apple GPUs read both through the same cache, but this is a performance point to look at after the port (docs/performance.md).

### 2.4 Results of the spike

Method: three full `--renders` runs (260 cases each, 2 jobs) on the same commit's build: **(1)** Metal only (the control), **(2)** the first HLSL run, **(3)** the final HLSL run (after the two fixes of 2.3). The pictures of (2) and (3) are compared with the control's pixel by pixel; the project's own limit (more than 300 pixels differing by more than 2 levels) is what `tools/regress.sh` applies against the stored baselines.

| | Metal control | HLSL, first run | HLSL, final |
|---|---|---|---|
| cases past the regress limit against the stored baselines | 0 (57 differ a little: the baselines are older than the code, the known noise) | 12 | **0** (all 260 pass) |
| cases identical to the Metal control, bit for bit | | 72 | **99** |
| cases that differ from the control by at most 1 level in every pixel | | | 105 |
| ... by at most 2 levels | | | 51 |
| ... with some pixels more than 2 levels off | | 188 differ in all; 12 past the limit | 5: `ui_cursor_centre`, `_left`, `_right` (129 pixels, at most 5 levels: FIRe's half precision); `gs_park_ao` (9 pixels, 5); `strip_curtain_swing` (2 pixels, 3) |

What the cases show about the risks:

- **Invariance and the depth-equal passes survive.** `nursery_water` (the swamp puddles, three sheets 2 cm apart), `nursery_decals` (the cracks over the wall) and `frontgates` are 0 pixels from the control with `rabbids/basic.hlsl` and `basicOpaque` in HLSL and `SfxMat`, `crackDirt` and every other library still Metal. The one failure of the first run was a skinned position's last bit (2.3, item 1), and it showed up as exactly the symptom the engine's notes describe: decals that stop passing their LESSEQUAL test.
- **The lighting pass and the culling kernel**: the cases with lights are within 1 or 2 levels at most (the lighting arithmetic is written the same; the last-bit differences are the expression splitting of 2.3), and `frontgates`, the shadowed spot `church_plank_spot_shadow` and the RNM leaves `rnm_leaves` are identical.
- **FIRe** (function constants, `min16float` instead of `half`): the HUD cases are within 2 levels; the three cursor cases are the largest differences of the run, 129 pixels at up to 5 levels.
- **A bug the cases found that would have been invisible otherwise**: `pow` (2.3, item 2): 43,653 pixels of the nurse's hair, with the interface by name and the invariance both correct.

Build time (this machine, the six libraries, 19 entry points, run one after the other so the stages add up): **Metal 3.1 s** (`metal -c` 2.7 s, `metallib` 0.35 s) against **HLSL 2.8 s** (`glslangValidator` 0.36 s, `zd_spirv_to_msl` 0.08 s for all, `metal -c` of the generated MSL 2.2 s, `metallib` 0.11 s): the front end costs about a tenth of the Metal compile. A clean build of all 39 shader libraries, as the build runs it (2 jobs, 34 of them Metal and 5 of the six spike libraries counted in the HLSL steps), took 11.5 s against 5.3 s for the all-Metal build: the HLSL steps are more numerous (one chain per entry point, 108 for the whole set), so a full conversion would cost roughly 15 to 20 s of wall time in a clean build with 2 jobs, and nothing in an incremental one beyond the libraries touched.

Verdict on keeping the spike: it is small (the HLSL, a 175-line tool, an 80-line cmake file, nine lines in `CMakeLists.txt`), off by default and does not touch the default build or any C++ object, so it is **worth keeping** as step 1's starting point; remove it with section 6 if the plan is dropped.

## 3. The recommended design

**Route: HLSL source, glslang (later DXC) to SPIR-V, our small `zd_spirv_to_msl` over SPIRV-Cross to Metal, Apple's `metal` and `metallib` to the libraries the renderer already loads.** SPIR-V is the one thing every backend shares: the Vulkan backend reads it as it is, the Direct3D backend gets HLSL from the same SPIR-V (or, with DXC, DXIL from the same HLSL).

### 3.1 Where things live

- **HLSL sources** replace the `.metal` files **in place**, one file at a time: `engine/shaders/<dir>/<name>.hlsl` is what `<dir>/<name>.metal` is today, so it follows the same rule as the game's `.fx` (same folder, same name, same case; engine.md, Shaders). Headers are `<name>.hlsli` after the `.fxh`/`.h`. Entry points keep the game's names and the suffix rule for variants. A `.metal` file is deleted in the same commit its `.hlsl` arrives. `zd/` keeps what has no `.fx`.
- During the migration only, the spike's `hlsl` tree was a parallel tree so that it could be removed; step 1 moved it into place (done: the headers went beside the `.h` they follow, with rooted includes (`#include "include/CommonReg.hlsli"`, as the Metal files write theirs); a `.h` stays until the last `.metal` that includes it is converted, so for now a few headers exist twice and are kept equal by hand).
- **Binding macros** (done in step 1). The spike wrote `register(t3, space1)` directly; the shaders now say `SHADER_TEXTURE(3)`, `SHADER_BUFFER(3)`, `SHADER_CBUFFER(1)`, `SHADER_RWBUFFER(2)`, `SHADER_SAMPLER(0)` and `SHADER_ATTACHMENT(0)` from `system/system.hlsli`, so that the one decision "which space is which kind" is one header, and a backend with another layout (SDL_GPU wants descriptor sets per stage, not per kind, as far as I know: not checked) changes one file. They expand to exactly the registers the spike had, and the generated Metal source is the spike's, line for line. (The `ZD_` prefix is the convention's own for build-level names; `tools/cleanup_names.py` reserves `ZD_*` for the environment variables, so these six are not rows of `names.csv`.)
- **Samplers**: the `//zd:sampler` line (2.2) stays the single source of a baked sampler's state. Samplers the host creates (the shadow compare sampler, the clamp and linear ones) stay on the host.
- **Constants shared with the C++**: `FrameUniforms`, `DrawUniforms`, `GpuLight` are declared twice (`Render/Metal/GpuTypes.h` and `CommonReg.hlsli`) and must be kept equal by hand. A later step should have the build check the sizes (a `static_assert` on the C++ side against the sizes `spirv-cross --reflect` reports for the HLSL), not generate either file.

### 3.2 Defines and permutations

Start with none: the shaders already branch on per-draw flags, and the spike shows the six FIRe constants work as specialisation constants on Metal. If a variant ever has to be a real compile-time define (a faster lighting shader, or a backend with no specialisation constants, which means Direct3D 12), the rule is the original's own: **a table of used combinations**, a variants.csv table beside the shaders (`library, entry, defines, key`), one compile per row with `-D`; the key is the exe's own style (low bits the file, then the technique, then the define mask: the PC cache's `keyList` shows the 1,838 the game compiled, [shader-audit.md](../formats/shader-audit.md)). The loader asks for `(library, entry, key)`. Nothing is generated from the other 2^N combinations.

### 3.3 The generated MSL, the cache (wave 8d), the Metal backend

- **Generated MSL is build output only**: it lives under the build folder (`build/shaders/hlsl/<lib>/<entry>.metal`), is never committed, and is kept so a GPU capture or a bug report can read it.
- **The Metal backend does not change**: it loads `shaders/<dir>/<name>.metallib` with `fn(file, entry)` as now; function constants, slots and `Renderer::Impl::fn` stay. What the backend gains: nothing at run time; there is no HLSL compile at start-up, so there is nothing to wait for.
- **The shader cache of wave 8d** ([wave8-logging-parity.md](wave8-logging-parity.md) 3.4: the exe checks three lists in `Cache` and logs "Initializing shaders..."). *Step 1 provides the hook only: `Shaders.cmake` fills the global property `ZD_SHADER_LIBRARY_TABLE`, one row `<library>|<function:stage[:flag]>,...` per HLSL library (the list of what the manifest describes); nothing reads it yet, and no manifest is written.* After this port the build writes **a manifest next to the libraries**, `shaders/shaders.manifest`: per library, per entry point and per variant key, the hash of the HLSL text and the tool versions that made it, plus the files' names. At start the renderer reads it and logs one line (as the exe does after the cache check) and, with `/shaderlog`, one per entry. If a library is missing it is a fatal error with a message (8a's path), not a silent fallback. Metal's own pipeline cache is the driver's and stays out of it. This is a **parity-in-spirit** answer (the original's cache is compiled bytecode, ours is prebuilt): there is no start-up compile to cache, and the doc of 8d should say so instead of building a cache that does nothing.
- **Naming** follows [conventions.md](../conventions.md): the HLSL files by the `.fx` rule above; the tool is `zd_spirv_to_msl` (the frozen `zd_` prefix of build targets and tools), its C functions camelCase; constants `kName`; every new name that is ours goes in `docs/names.csv`.

### 3.4 How another backend reuses the same sources

| Backend | Compile | Binding | Specialisation | Framebuffer fetch | Invariance |
|---|---|---|---|---|---|
| Metal (now) | HLSL, SPIR-V, MSL, metallib | register = Metal slot | function constants | `[[color(0)]]` | `[[position, invariant]]` set by `zd_spirv_to_msl` |
| Vulkan | HLSL, SPIR-V, used as is | space = descriptor set, register = binding (already valid for Vulkan 1.1: `spirv-val` passes) | specialisation constants | subpass input (the three shaders); needs a render pass with input attachments | the `Invariant` decoration, put in by a small SPIR-V pass (our driver does it through SPIRV-Cross's API for Metal; for Vulkan the SPIRV-Tools library can; untested here) |
| Direct3D 12 | DXC to DXIL from the same HLSL (or `spirv-cross --hlsl` and DXC) | space = root-signature table | none: compile the used combinations (3.2) | none: the two additive ones become blend state; the shaft composite needs a copy of the target | `precise` on the position expression, which DXC honours; every vertex stage calls one shared position function |
| SDL_GPU | SDL_shadercross, or the SPIR-V above | its own set layout (the macros of 3.1) | none | none | not exposed (not checked) |

### 3.5 Steps (agent-sized) and what each costs in baselines

Every step is checked with the full `--renders` run (260 cases) against the Metal build **of the same commit**, and with `tools/cleanup_fingerprint.py` unaffected (it fingerprints the C++ object code, which these steps do not touch). The baselines in `out/regress/base` are Metal's; any case that moves is listed, with the reason, as the project's rules say.

| # | Step | Size | Cases that may change |
|---|---|---|---|
| 0 | The user's answers (section 5); decide whether to install DXC; decide where the `Invariant` pass lives | none | none |
| 1 | **Foundation (done 2026-11-25).** Move the spike into place (`.hlsl` beside the `.metal`, then delete the six `.metal`), `zd_shader_library` in a Shaders.cmake beside the shaders with the per-OS hook, the binding macros, the manifest (wave 8d), `zd_spirv_to_msl` kept, docs (`engine.md`, `architecture.md`, `names.csv`). The six spike libraries stay the first six. | 1 agent | `ui_cursor_*` (129 pixels, at most 5 levels, FIRe's half precision: 2.4) unless DXC is installed first |
| 2 | **Full-screen and post**: `core/*` rest, `postprocess/*` (9 files, about 900 lines), `zd/core/*`. Mostly arithmetic and texture reads. The zoom blur's `half` is the one precision point. | 1 agent | post cases (`eye_*`, `weather_*`, `scanner_*`, the DOF and bloom ones): expected identical |
| 3 | **Lighting**: `shadowMap`, `shadowFiltering`, `lightShaft`, `ambientOcclusion`, `environmentLight` x 2, `lensFlare` x 2, the rest of `deferredLight`'s headers (`SunShadowConsts`). Depth compare, atomics from a pixel stage, texture writes. | 1 agent | shadow, shaft, flare cases: expected identical; a `pow` or `clamp` spelling difference shows up here |
| 4 | **Materials, G-buffer side**: `crackDirt`, `selfIllumOpaque`, `skyMat`, `smog`, `picking`, `collision`, `gbufferDepth`, then `ProjectorMaterial`. The `--by-name` path disappears here since both stages of every library are HLSL. | 1 agent | decals, CCTV, sky, smog, wounds: expected identical, except invariance edge cases (the Nursery's swamp, decals over walls) |
| 5 | **Materials, forward side**: `SfxMat` (606 lines, the biggest and the one whose position must match `basic`'s), `GPUSprite`, `vertexTransparency`, `LDRBloom`, `refraction`, `str_text`, `bink` | 1 agent | refraction, particles, bloom, text: expected identical |
| 6 | **Retire the Metal sources and the overlay's text shader** (move the string in `TextRenderer.mm` to HLSL under `engine/shaders/zd/`), update every doc, remove `ZD_HLSL_SPIKE`. | 1 agent | none |
| 7 | **Per-backend** (a separate plan with the second renderer): Vulkan or D3D12 build lines in `Platform/<OS>.cmake`; a SPIR-V `Invariant` pass; the framebuffer-fetch fallbacks; the 32-lane assumption in `cs_cull_lights`. | per backend | none on Metal |

**Result of step 1 (2026-11-25).** Checked as the plan says, against the Metal build of the same commit (`471f35e5e`, built apart):

- **A clean build from nothing works** (`cmake -S engine -B <dir> -G Ninja`, `ninja`): the six libraries' 19 entry points go through glslang, `zd_spirv_to_msl`, `metal` and `metallib`; the 33 other libraries are built as before. Without the compilers the configure stops at once and names the Homebrew package (tested by hiding them).
- **The generated Metal source is the spike's**, file for file (19 files; the three FIRe files differ only in the numbers of SSA temporaries, `_135` against `_139`, because `basic_Rendering.hlsl` now includes `system.hlsli`), and the six `.metallib` are **byte for byte** the ones the spike's build made: the move, the binding macros and the restored comments change no shader code.
- **All 260 `--renders` cases pass** against the stored baselines (no baseline changes); the headless `--texts` are in the commit's report. Against the Metal build of the same commit, 98 cases are identical, 105 differ by at most 1 level in every pixel, 51 by at most 2, and **six** have pixels more than 2 off: `ui_cursor_centre`, `_left` and `_right` (129 pixels, at most 5 levels: FIRe's `min16float`, as the plan says), and two more the spike's own table already listed, `gs_park_ao` (9 pixels, 5 levels: the lighting pass's last bits) and `strip_curtain_swing` (2 pixels, 3 levels). A sixth, `gs_park_ao_lyngame` (31 pixels, 10 levels), moved in the full run only: run alone, twice, the new build gives exactly the Metal build's picture, and its own two runs differ from each other, so it is run-to-run noise of that case and not the shaders.
- **The C++ is unchanged**: `tools/cleanup_fingerprint.py` over the two builds finds no code difference except the three objects that embed an absolute source path (`__FILE__` in the asserts; the two build folders are at different paths: +47 characters in one string, exactly the difference of the two prefixes) and the new `zd_spirv_to_msl` object.

Order is by risk: the simplest first so that every later step starts with the pattern proven and the foundation settled. `rabbids/basic.hlsl` is already converted in the spike; the other big one, `SfxMat`, is last because its positions must match `basic`'s and the skinned ones are the trap of risk 1.

## 4. Risks

1. **Position invariance across compilers, and the last bit of a sum.** The spike showed both halves: the unskinned positions match (`nursery_water`, `nursery_decals`: 0 pixels), the skinned ones did not until the skinning sum was written as `mad` (2.3, item 1; 12 cases had moved). The same trap exists for any vertex stage whose position comes from more than one multiply: SfxMat's particle and skinned stages, `GPUSprite`, the shadow maps' push. When every library is HLSL the two sides share one source for the position math and the problem goes away, but the order of the steps (3.5) matters in between, and a **fused-multiply-add check on every converted vertex stage** (the LLVM `fmuladd` count against the Metal original) should be part of each step. On Vulkan and Direct3D the `Invariant` decoration and `precise` must be added by us (3.4); that is untested here (no Vulkan or Direct3D device).
2. **Translator renames** (`pow` to `powr` found; others possible). Mitigation: the regress, one entry point swapped at a time when something moves (the method that found it), and a short list in the driver of the spellings it puts back.
3. **glslang's HLSL front end** is frozen and lacks 16-bit texture types; a feature we need next may simply not parse. Mitigation: DXC (route c1) is a drop-in for the first command of the chain; the HLSL written for glslang is plain SM5-style and compiles with DXC.
4. **Half precision**: two shaders. The spike's float32 differs from Metal's half by at most 5 levels in 129 pixels of the three cursor cases. DXC would restore it.
5. **Wave width** in `cs_cull_lights`: the 32-bit mask word assumes 32 lanes. Harmless on Metal; on other hardware the kernel must build its word from a ballot of any width, or use a 32-thread slice.
6. **Framebuffer fetch** in three pixel stages: Direct3D has none (3.4).
7. **Texture arrays in SDL_GPU** (`deferredLight`'s 10 cubes and 8 masks): if SDL_GPU is chosen, the lighting pass needs a texture atlas or a texture-array rewrite. Raw Vulkan and Direct3D 12 handle them.
8. **Toolchain installs**: today glslang and SPIRV-Cross are Homebrew packages. A build on another machine, or a user without Homebrew, needs them; the repository already downloads one library at build time (astc-encoder, into `~/.cache`), so the same could be done for these two. This is question 4.
9. **What the cases do not see**: the 260 render cases only cover what they look at; a draw path no case shows (a rare material, the editor-only picking pass) can differ unseen. Each step should list which entry points its cases never run, and cover those by a census or a purpose-built case.
10. **Timeline fit**: [README](README.md) says plans here are built after the faithful milestone; the work changes no behaviour and should land with identical output, so it can also go on `pc-base` as cleanup. Question 1.

## 5. What the user must decide

1. **When**: before the `pc-base` freeze, as a cleanup with identical output (my recommendation if step 1 can be made to produce 0 changed pixels; the one known cost is the three `ui_cursor_*` cases, 129 pixels at up to 5 levels, while we stay on glslang), or on `enhancements` after it?
2. **Install anything?** Nothing is needed to continue with route a. With one install, **DXC** (which also comes in the LunarG Vulkan SDK together with Slang, glslang and SPIRV-Cross) the HLSL front end becomes the maintained one, `half` returns, and a Direct3D 12 build can use the same sources. Recommended before step 2, not before step 1. May I install it, or do you want it vendored under `~/.cache` like astc-encoder?
3. **Slang or SDL_shadercross instead of route a?** Slang would drop SPIRV-Cross and `zd_spirv_to_msl` (one tool for all targets); SDL_shadercross would pair with SDL_GPU. Both are installs the spike could not test. My answer is "a, then revisit when the second backend is chosen", but the choice of the second backend (SDL_GPU, raw Vulkan or Direct3D 12) is the user's and decides two things: the binding macros (3.1) and whether `deferredLight`'s arrays of textures stay.
4. **Where do the compilers come from** on a machine that is not this one: Homebrew (documented in `docs/engine.md`), or fetched and built by CMake like astc-encoder?
5. **Accept small differences?** Are the 129 pixels (at most 5 levels) of the three `ui_cursor_*` cases while we are on glslang acceptable, or must every one of the 260 cases stay identical (then step 1 waits for DXC)?
6. **Is the Metal source deleted** at step 6 (my recommendation: yes, a second source of truth would rot), or kept as a reference build?
7. **Framebuffer fetch**: accept per-backend variants of the three shaders that use it (Direct3D: blend state and a copy for the shaft composite), or change the Metal passes to fixed-function blending where it is exact (the two additive ones) so that fewer shaders need one?
8. **The overlay's text shader** (a string in `TextRenderer.mm`): move it to HLSL with the rest (recommended, step 6), or leave the status overlay macOS-only?

## 6. Removing the spike

*Superseded by step 1: the spike is the shaders now and there is no switch to turn off.* Had the plan been dropped: delete the `hlsl` tree (HLSL, tool and cmake file) and the option block in `engine/CMakeLists.txt` (the lines from `option(ZD_HLSL_SPIKE ...)` to its `endif()` and the `if(ZD_HLSL_SPIKE AND name IN_LIST ...)` skip in the shader loop). Nothing else refers to it; the Metal build never did.
