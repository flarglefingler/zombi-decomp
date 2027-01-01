#pragma once

// Renderer::Impl: the private state of the Metal renderer and the declaration of all its passes.
//
// Renderer (Render/Renderer.h) is the public face; everything behind it lives in this one struct, which the files of
// Render/Metal/ and of the neutral folders beside it define a group of members each (every file includes this header
// and uses the members of the passes before and after its own, as the frame runs one pass into the next). The files
// marked (plain) are plain C++ in a folder of Render/ of their own (V2 of docs/after-finishing/vulkan-backend.md): they
// call no Metal function and read the Metal objects of this struct through MetalForPlainCpp.h:
//   Device.mm            the constructor, the shader libraries, every pipeline and sampler state, the render targets
//   Renderer.mm          the frame (encode, encodeView, encodeDisplayView, encodeScene), the scene and particle
//                        set-up, the engine clocks (advance), the offscreen renders and the PNG writer
//   Constants/FrameConstants.cpp (plain)  the frame's constants block (FrameUniforms) from the view's settings
//   Resources.mm         textures and meshes on the device (uploads, the cached objects)
//   Resources/Resources.cpp (plain)  materials, the preparation over the loading frames, the sweep of the resources of
//                        earlier level states
//   Scene/Scene.cpp (plain)  the draw lists built from the scene, the LODs, the sectors, the placements, the matrices
//   VisualItems.mm       the run-time objects' visual items (the first-person body's parts)
//   FrameBuffers.mm      the draw of one scene item into the G-buffer (drawItem and its helpers)
//   Lights.mm            the environment lights' cube captures, the tiled light culling pass
//   Lights/Lights.cpp (plain)  the lights of the frame, their bounds and the forward pick
//   Shadows.mm           the passes of the spot lights' shadow maps and the sun's shadow map and screen mask
//   Shadows/Shadows.cpp, Shadows/ShadowPool.cpp (plain)  the maps' levels, casters and redraw rules, the sun's pick
//                        and cascades, which shadowed spots get a map
//   Forward.mm           the forward pass (the transparency list) and the SplashRabbids constants and bindings
//   Particles.mm         the particle, trail, effect and sprite vertex buffers and the draw
//   Particles/Particles.cpp (plain)  the particle quads, mesh particles, trails, line effects and GPU sprites
//   Projectors.mm        the Projector material layer and the texture projectors
//   PostEffects.mm       the light shaft mesh, the lens flares and the refraction pass
//   PostProcessing.mm    the post chain (tone mapping to chromatic aberration), the post-process mask, the border
//   PostProcessing/PostConstants.cpp (plain)  the remanence, DOF and bloom passes' constants
//   AmbientOcclusionBloom.mm  the LDR bloom batch and the screen-space ambient occlusion
//   AmbientOcclusion/AmbientOcclusion.cpp (plain)  the AO's constants block and its sample pattern
//   ViewSettings/ViewSettings.cpp (plain)  where a view's render settings come from and how they are combined
//   UserInterface.mm     FIRe's draws, the STR strings and the Bink videos
//   Debug.mm             the debug draws and dumps (ZD_PICK, ZD_SHOW_COLLISION, ZD_SHOW_NAVMESH, the shadow dumps)
//   BenchSupport.mm      the benchmark runs' offscreen frames, the draw counters and the resources' sizes
// The shader-matching structs and constants are in the other headers (Render/Constants/GpuTypes.h,
// Render/Resources/Materials.h, Render/Scene/DrawItem.h, Render/Lights/Lights.h, Render/ViewSettings/ViewSettings.h,
// Metal/PostEffects.h, ...); the array sizes of the structs declared in this file that mirror a shader's constants are
// float4 counts of the .hlsl file next to them (matrices 16, vectors 3 or 4).
// docs/engine.md, Renderer, lists which file holds what.
//
// The members are grouped under heading comments by the pass that owns them. Their ORDER is the object's layout and the
// order the constructor initialises them in: a member is never moved, only the heading before it.

#include "Render/Renderer.h"
#include "Render/Metal/Device.h"
#include "Render/Metal/UserInterface.h"
#include "Render/Metal/FrameBuffers.h"
#include "Render/Metal/ImplLayout.h"
#include "Render/Metal/GpuProfiler.h"
#include "Render/MetalForPlainCpp.h"

// The Metal files take the format table and the `PixelFormat` mapping; the plain C++ files (Render/Scene, Lights,
// Shadows, Resources, Particles, ViewSettings: the backend-neutral half of Impl) read the same struct without them
#ifdef __OBJC__
#include "Render/Metal/PixelFormatMetal.h"
#include "Render/Metal/GpuFormats.h"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <future>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "Gear/Logging/Log.h"
#include "Bink/BinkPlayer.h"
#include "K3D/ShadowMapPool.h"
#include "K3D/Textures.h"
#include "K3D/GpuSprite/SpritePack.h"
#include "Particles/ParticleSystem.h"

#include "Render/Constants/GpuTypes.h"
#include "Render/Lights/Lights.h"
#include "Render/ViewSettings/ViewSettings.h"
#include "Render/Metal/PostEffects.h"
#include "Render/PostProcessing/PostProcessing.h"
#include "Render/AmbientOcclusion/AmbientOcclusionBloom.h"
#include "Render/Metal/Projectors.h"
#include "Render/Particles/Particles.h"
#include "Render/Resources/Materials.h"
#include "Render/Scene/DrawItem.h"

namespace Host::Render {

using namespace detail;

struct Renderer::Impl {
    // ---- Sizes of the arrays below and the defaults of members ----

    // Blend-mode slots of the pipelines kept by blend mode: 0 (none, or the refraction composite) and the states 1..4
    static constexpr u32 kBlendModeSlots = 5;

    // The decal pipelines: [GpuMaterial::decalBlend 0 alpha blend, 1 additive, 2 multiply][decalTargets 0..7]
    static constexpr u32 kDecalBlendSlots = 3;
    static constexpr u32 kDecalTargetSlots = 8;

    // RenderTargetID_EnvLight's cubes of 128, 64, 32, 16 and 8
    static constexpr u32 kEnvCaptureLevelSlots = 5;

    // A Bink video's textures: Y, Cr, Cb and the optional alpha (0x4B62B0)
    static constexpr u32 kVideoPlaneSlots = 4;

    // postProcessMaskDraw: rigid and skinned, and one pipeline per colour-write mask state (0x4F3E90's 16, plus the
    // blend state of the +0x17C = 4 layers)
    static constexpr u32 kPostProcessMaskKindSlots = 2;
    static constexpr u32 kPostProcessMaskStateSlots = 17;

    // The benchmark runs' offscreen frames: three, like the window's drawables
    static constexpr u32 kBenchDrawableSlots = 3;

    // Remanence's per-view buffers, one for each of the four CAM views [I] (indexed by viewIndex, up to 3)
    static constexpr u32 kRemanenceViewSlots = 4;

    // bloomRT: the downscaled scene, then the brightpass/blur ping-pong
    static constexpr u32 kBloomTargetSlots = 3;

    // The sun's cascades (0x49DA40)
    static constexpr u32 kSunCascadeSlots = 4;

    // A LOD set's levels
    static constexpr u32 kLodLevelSlots = 6;

    // The view's precomputed-light factors (the settings' +0xB0..+0xBC, 0x480D30), one per group
    static constexpr u32 kPrecompFactorSlots = 4;

    // A render instance's lightmap set holds the plain map and, for an RNM set, two more (RNM2, RNM3)
    static constexpr u32 kRnmExtraMapSlots = 2;

    // The environment lights' types (GpuLight::misc[0]): 6 to 8
    static constexpr u32 kEnvLightFirstType = 6;
    static constexpr u32 kEnvLightLastType = 8;

    // The materials' key: (layer << 32) | the .mta key
    static constexpr u32 kMaterialKeyLayerShift = 32;

    // [I] A trail, effect or GPU sprite draw's u8_ZList when its source names none (DrawItem::zList's default too)
    static constexpr u8 kZListDefault = 3;

    // An emitter's G-buffer draws' stencil before the .par's draw mask changes it (DrawItem::stencil)
    static constexpr u8 kEmitterStencilDefault = 0x01;

    // The camera's defaults until the first frame (0x4A08B0), and the main camera's vertical field of view
    static constexpr f32 kViewFovYDefault = 1.05f;
    static constexpr f32 kClipNearDefault = 0.05f;
    static constexpr f32 kClipFarDefault = 10000.0f;

    // ---- Device, queue and the pipelines of the G-buffer, the lighting and the post chain (Device.mm) ----

    id<MTLDevice> device;
    id<MTLCommandQueue> queue;
    id<MTLRenderPipelineState> gbufferOpaque;
    id<MTLRenderPipelineState> gbufferMask;
    id<MTLRenderPipelineState> gbufferMaskDxt1;  // GM_ps_Main_AlphaTestDxt1: an alpha-tested DXT1 diffuse
    id<MTLRenderPipelineState> basicOpaquePass;
    id<MTLRenderPipelineState> lighting;
    id<MTLRenderPipelineState> shadow;
    id<MTLRenderPipelineState> shadowMask;
    id<MTLRenderPipelineState> forwardBasic[kBlendModeSlots];  // rabbids/basic.hlsl tech_Forward, by blend mode 1..4
    id<MTLRenderPipelineState> vertexTransparencyPass;
    id<MTLRenderPipelineState> vertexNoLightingPass;
    id<MTLRenderPipelineState> selfIllumPass;
    id<MTLRenderPipelineState> scenePass;
    id<MTLRenderPipelineState> downscale;
    id<MTLRenderPipelineState> bloomBrightpass;
    id<MTLRenderPipelineState> bloomBlur;
    id<MTLRenderPipelineState> postPass;
    id<MTLRenderPipelineState> flarePass;
    id<MTLRenderPipelineState> gammaPass;

    // ---- Display entries, the TV view and the game's viewport in the window ----

    // A display entry's view drawn into its rectangle (zd/core/display_view.hlsl) from displayTarget,
    // the view rendered at the window's size (renderer.mm, encodeDisplayView)
    id<MTLRenderPipelineState> displayViewPass;
    id<MTLTexture> displayTarget;

    // The TV view's image before its FIRe players and 2D text (encode), which a display entry's
    // rectangle shows where its view drew nothing (docs/deviations.md T250)
    id<MTLTexture> tvViewCopy;
    id<MTLTexture> gammaTarget;

    // The game's viewport in a window of another aspect (Camera/View.h): the whole frame is
    // drawn at the viewport's size into viewportTarget, then set into the window over the uncovered
    // part's colour by viewportPass (zd/core/gamma.hlsl, ps_DisplayViewport)
    id<MTLRenderPipelineState> viewportPass;
    id<MTLRenderPipelineState> gammaViewportPass;  // the ramp written into the viewport's rectangle: both in one pass
    id<MTLTexture> viewportTarget;
    f32 displayGamma = 1.0f;

    // ---- The post chain's pipelines, the lens flares and the lens dirt ----

    id<MTLRenderPipelineState> dofFirst;
    id<MTLRenderPipelineState> dofBorder;
    id<MTLRenderPipelineState> dofBlur;
    id<MTLRenderPipelineState> zoomBlurPass;
    id<MTLRenderPipelineState> aaPass;
    id<MTLRenderPipelineState> postPassHdr;
    id<MTLRenderPipelineState> chromaticPass;
    id<MTLRenderPipelineState> fogPass;
    id<MTLRenderPipelineState> skyPass;
    id<MTLComputePipelineState> flareVisibilityPass;
    id<MTLComputePipelineState> dirtRestorePass;  // cs_restore_lens_dirt
    std::unordered_map<u32, id<MTLTexture>> restoredDirts;  // deviations.md #3, by texture key
    id<MTLRenderPipelineState> flareQueryPass;
    id<MTLBuffer> flareHits;  // per flare: 1 when a pixel of its box passed the depth test this frame
    id<MTLBuffer> flareVisibility;  // one float per flare, kept across frames (0xC13C60's +0x84)
    std::vector<u8> flareSeen;  // per flare: collected by this view (encodeLensFlareQueries)
    std::vector<GpuLensFlare> flares;
    std::unordered_map<u32, id<MTLTexture>> rawTextures;  // textures uploaded without the sRGB decode

    // ---- Decal and state objects shared by the passes, and the fallback textures ----

    id<MTLRenderPipelineState> decalPipelines[kDecalBlendSlots][kDecalTargetSlots];  // [decalBlend][decalTargets]
    id<MTLDepthStencilState> depthWrite;
    id<MTLDepthStencilState> depthOff;
    id<MTLDepthStencilState> depthDecal;
    id<MTLDepthStencilState> depthAlways;
    id<MTLSamplerState> sampler;
    id<MTLSamplerState> shadowSampler;
    id<MTLSamplerState> pointWrapSampler;
    id<MTLSamplerState> clampSampler;
    id<MTLTexture> white;
    id<MTLTexture> blackCube;

    // ---- Environment lights (Lights.mm) ----

    // Environment lights (types 6-8). A light with a cubemap (.tex) uses it; one without gets a
    // cube captured at run time (0x4B13C0) from a pool of ten (0x4C4310), redrawn only when its
    // cube was taken by another light.
    struct EnvLight {
        u32 light = 0;  // in lights
        std::shared_ptr<const LyN::K3D::Light> data;
        std::string name;  // its object's
        id<MTLTexture> baked;  // the light's cubemap; nil: captured at run time
        Gear::Vec3 capturePosition;  // the object's position + t_OffsetRendering (0x4B2C90)
        f32 reach = 0;  // the visibility test's sphere (< 0: everywhere)
        i32 pool = -1;  // its captured cube, valid while that entry's serial is still `serial`
        u32 serial = 0;
    };

    std::vector<EnvLight> envLights;
    struct EnvCube {
        id<MTLTexture> texture;  // RenderTargetID_EnvLightCubeTexture: A8R8G8B8, 128², 5 levels
        u64 lastUsed = 0;  // the frame it was last listed (0x4C41B0)
        u32 serial = 0;  // bumped each time it's handed to a light
    };

    static constexpr u32 kEnvPoolSize = 10;
    EnvCube envPool[kEnvPoolSize];
    // RenderTargetID_EnvLight: A2R10G10B10 cubes of 128, 64, 32, 16 and 8
    id<MTLTexture> envCaptureLevels[kEnvCaptureLevelSlots];
    id<MTLRenderPipelineState> envPackPass;
    id<MTLRenderPipelineState> envFilterPass;
    id<MTLRenderPipelineState> envCopyPass;
    u64 envFrame = 0;
    bool envCapture = true;  // ZD_NO_ENV_CAPTURE=1: lights without a cubemap draw nothing
    std::vector<id<MTLTexture>> envCubeOf;  // per light, this frame: its cubemap (baked or a valid capture), or nil
    std::vector<id<MTLTexture>> frameEnvMaps;  // this frame's list of environment lights' cubemaps (misc.z - 1)

    // ---- Meshes, textures, samplers and videos (Resources.mm, UserInterface.mm) ----

    std::unordered_map<u32, GpuMesh> meshes;
    std::unordered_map<u32, f32> bvRadii;  // per mesh: DrawItem::bvRadius
    std::unordered_map<u32, id<MTLTexture>> textures;
    std::unordered_map<u32, id<MTLSamplerState>> addressSamplers;  // by (filter << 16 | U << 8 | V), see textureSampler
    struct VideoTexture {
        std::unique_ptr<LyN::Bink::Player> player;
        const LyN::Bink::Frame* eventFrame = nullptr;
        id<MTLTexture> planes[kVideoPlaneSlots];  // Y, Cr, Cb, optional alpha (0x4B62B0)
        id<MTLTexture> rgb;
        bool dirty = false;
    };

    std::unordered_map<u32, VideoTexture> videoTextures;
    VideoTexture fullScreenVideo;
    std::vector<LyN::Events::EventVideoFrame> eventVideoFrames;
    std::vector<std::shared_ptr<const LyN::Bink::Frame>> eventFrameOwners;  // eventVideoFrames' frames
    id<MTLRenderPipelineState> binkPass;
    id<MTLRenderPipelineState> binkTexturePass;
    u32 bootImageKey = 0;
    f32 bootImageAlpha = 0;
    id<MTLRenderPipelineState> bootImagePass;
    id<MTLRenderPipelineState> borderPass;
    MTLPixelFormat borderPassFormat = MTLPixelFormatInvalid;
    ViewSettings::Border tvBorder;  // the TV view's border as its last encodeView resolved it

    // ---- Materials and the preparation of the scene's resources over the loading frames (Resources.mm) ----

    std::unordered_map<u64, GpuMaterial> materials;  // by (layer << 32) | .mta key
    const LyN::K3D::Scene* warmScene = nullptr;
    u64 warmGeneration = 0;
    std::vector<u32> warmMeshes;
    std::vector<u32> warmLightmaps;
    std::vector<u32> warmMaterials;
    std::vector<u32> warmVisuals;  // Scene::kitVisuals: the .vii keys of the objects the gamecode spawns
    std::vector<u32> warmKitMaterials;  // their parts' materials
    enum class WarmKind { Mesh, Texture, Material, Visual };
    std::future<std::unique_ptr<LyN::K3D::Assets>> warmBatch;
    size_t warmRemaining = 0;
    bool batchReady(WarmKind kind, const std::vector<u32>& keys, size_t at, LyN::K3D::Assets& assets);
    size_t warmMeshAt = 0;
    size_t warmLightmapAt = 0;
    size_t warmMaterialAt = 0;
    size_t warmVisualAt = 0;
    size_t warmKitMaterialAt = 0;
    const LyN::K3D::Scene* warmedScene = nullptr;  // the scene whose prewarm ran to its end (the next setScene)
    void warmKitVisual(u32 viiKey, LyN::K3D::Assets& assets);  // (resources.mm)
    void warmMaterial(u32 mtaKey, LyN::K3D::Assets& assets, bool kit = false);
    size_t warmSteps = 0;
    double warmMaxStepMs = 0;
    GpuMaterial fallbackMaterial;

    // ---- The sweep of the resources of earlier level states (Resources.mm) ----

    // The resources of the level states before the current one (Resources.mm): at the start of a
    // new state's preparation everything cached is a candidate, what the state asks for in the
    // meantime is struck off, and some frames after the state runs what no draw holds is let go
    struct SweepCandidates {
        std::unordered_set<u64> materials;  // by materials' key
        std::unordered_set<u32> meshes;
        std::unordered_set<u32> skinnedMeshes;
        std::unordered_set<u32> textures;
    } sweepCandidates;
    const LyN::K3D::Scene* sweepScene = nullptr;  // the scene whose preparation began a sweep (not yet set)
    bool sweepArmed = false;
    u32 sweepFrames = 0;  // frames since the state was set
    void sweepBegin(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets);
    void sweepKeepMesh(u32 key) { sweepCandidates.meshes.erase(key); }
    void sweepKeepMaterial(u32 mtaKey, int layer) {
        sweepCandidates.materials.erase((u64(u32(layer)) << kMaterialKeyLayerShift) | mtaKey);
    }
    void sweepKeepTexture(u32 key) { sweepCandidates.textures.erase(key); }
    void sweepStep();  // once a frame (advance)
    void sweepRun();

    // ---- The draw lists of the scene's instances (Scene.cpp) and the lists of each pass ----

    std::vector<DrawItem> opaque;
    std::vector<DrawItem> mask;
    std::vector<DrawItem> decals;
    std::vector<DrawItem> blend;
    std::vector<DrawItem> skies;
    std::vector<DrawItem> sfxOpaque;  // SplashRabbids blend mode 0 (tech_GBuffer)

    // The refraction list (view80+0x1244, pass bit 0x10): the K3D_material_Refraction layers
    std::vector<DrawItem> refractionItems;
    id<MTLRenderPipelineState> refractionPass;
    id<MTLRenderPipelineState> refractionParticlePass;  // refraction_3DPass.fx tech_Refraction
    id<MTLTexture> perturbationRT;  // RefractionPerturbationTex (A8R8G8B8, full size)

    // The LDR bloom list (view80+0x12D0, pass bit 0x100000): the K3D_material_LDRBloom layers, drawn by the
    // bloom pass (0x4BAC30) into "po_TempBloomTex", the batch buffer (AmbientOcclusionBloom.mm)
    std::vector<DrawItem> ldrBloomItems;

    // LDRBloom_3DPass.fx tech_RenderBloom3D; tech_Copy added
    id<MTLRenderPipelineState> ldrBloomDraw;
    id<MTLRenderPipelineState> ldrBloomComposite;
    id<MTLTexture> ldrBloomRT;  // po_TempBloomTex as the batch buffer (A8R8G8B8, the view's size)

    // The post-process mask list (view80+0x12E8, pass bit 0x80000): the K3D_material_PostProcessMask layers
    // (the scene's here, a run-time item's in itemPostProcessMask), drawn by 0x4B8950 into "PostProcessMaskTex"
    // (PostProcessing.mm).
    // One pipeline per colour-write mask (0x4F3E90's 16 states), and the blend state of the +0x17C = 4 layers;
    // rigid, skinned
    std::vector<DrawItem> postProcessMaskItems;
    id<MTLRenderPipelineState> postProcessMaskDraw[kPostProcessMaskKindSlots][kPostProcessMaskStateSlots];
    id<MTLTexture> postProcessMaskRT;  // PostProcessMaskTex (A8R8G8B8, the scene's size)

    // view80+8: the channels the mask layers write, set by their refreshes (0x4F42C0)
    u32 postProcessMaskBits = 0;

    // Spot shadow-map casters (pass 2, 0x5A6580): solid, and alpha-tested
    std::vector<DrawItem> shadowSolid;
    std::vector<DrawItem> shadowMasked;

    // ---- SplashRabbids shadow casters (Shadows.mm) ----

    // SplashRabbids casters with alpha test or noise (rabbids/SfxMat.hlsl ZOnly_vs_Main): mode 0
    // the layer's own tech_ZOnly with SHADOW_MAP, 1 tech_ShadowMapDB with USE_MASK. Their clocks
    // run, so the maps are redrawn every frame when there are any (as the original always does).
    struct SfxCaster {
        DrawItem item;
        u32 mode = 0;
    };

    std::vector<SfxCaster> shadowSfx;
    id<MTLRenderPipelineState> shadowSfxPass;

    // ---- Particles, trails, effects and GPU sprites (Particles.mm) ----

    // Particles: the same SplashRabbids pipelines with FW_vs_Main_Particle and the CPU-built quads.
    id<MTLRenderPipelineState> psfxForward[kBlendModeSlots];
    id<MTLRenderPipelineState> psfxOnlyRefract;
    id<MTLRenderPipelineState> psfxCopy;
    id<MTLRenderPipelineState> psfxGBuffer;
    const LyN::Particles::ParticleWorld* particleWorld = nullptr;
    struct EmitterGpu {  // per emitter: its instance constants
        DrawUniforms uniforms{};
        f32 radius = 1;  // half the bounds' diagonal, for picking forward lights
        std::vector<const GpuMaterial*> layers;  // the SplashRabbids layers it draws with
        std::vector<const GpuMaterial*> refractionLayers;  // its K3D_material_Refraction layers

        // Mesh particles: per mesh, a draw per part and material layer, placed per particle
        std::vector<std::vector<DrawItem>> meshItems;
        LyN::K3D::SectorList sectors;  // its system's object's sectors
        u8 stencil =
            kEmitterStencilDefault;  // its G-buffer draws' stencil, by the .par's draw mask (DrawItem::stencil)
    };

    std::unordered_map<const LyN::Particles::Emitter*, EmitterGpu> emitterGpu;

    // The run-time objects' systems (setRuntimeParticles) and their emitters' constants, made again
    // with every call (an emitter's address can be a new one's)
    std::vector<LyN::Particles::ParticleItem> runtimeParticles;
    std::vector<std::shared_ptr<const LyN::Particles::ParticleSystem>>
        runtimeParticleOwners;  // runtimeParticles' systems
    std::vector<TrailRender> runtimeTrails;
    std::vector<EffectRender> runtimeEffects;
    id<MTLRenderPipelineState> trailPass;
    struct TrailVertex {
        f32 position[3];
        f32 uv[2];
        u8 color[4];
    };

    struct TrailUniforms {
        f32 uv[8];
        f32 color[4];
    };

    struct TrailDraw {
        u32 first = 0;
        u32 count = 0;
        u8 zList = kZListDefault;
        Gear::Vec3 center;
        id<MTLTexture> diffuse = nil;
        TrailUniforms uniforms{};
    };

    id<MTLBuffer> buildTrails(const Camera& camera, std::vector<TrailVertex>& vertices, std::vector<TrailDraw>& draws);
    bool collectTrails(const Camera& camera, std::vector<TrailVertex>& vertices, std::vector<TrailDraw>& draws);
    struct EffectDraw {
        u32 first = 0;
        u32 count = 0;
        u8 zList = kZListDefault;
        Gear::Vec3 center;
        const GpuMaterial* material = nullptr;
        DrawUniforms uniforms{};
    };

    id<MTLBuffer> buildEffects(const Camera& camera, std::vector<LyN::Particles::ParticleVertex>& vertices,
                               std::vector<EffectDraw>& draws);
    bool collectEffects(const Camera& camera, std::vector<LyN::Particles::ParticleVertex>& vertices,
                        std::vector<EffectDraw>& draws);

    // The GPU sprite packs (Render/Metal/Particles.mm, shaders/material/GPUSprite.hlsl): the
    // world's manager (setSpritePacks), whose drawn packs' expired sprites the draw drops
    LyN::K3D::SpritePackManager* spritePacks = nullptr;
    id<MTLRenderPipelineState> gpuSpritePass[kBlendModeSlots];  // by blend: 0 none, 1..4 the blend states 0x25..0x28
    struct GpuSpriteDraw {
        u32 first = 0;  // sprites in the frame's buffer
        u32 count = 0;
        u8 zList = kZListDefault;  // the pack's item's u8_ZList (+0x92 of 0x4D0790's 0x30001 at +0x90)
        Gear::Vec3 center;  // its box's
        u32 blend = 1;
        id<MTLTexture> diffuse = nil;
        GpuSpriteUniforms uniforms{};
    };

    id<MTLBuffer> buildGpuSprites(const Camera& camera, std::vector<LyN::K3D::SpriteRecord>& sprites,
                                  std::vector<GpuSpriteDraw>& draws, bool viewFog);
    bool collectGpuSprites(const Camera& camera, std::vector<LyN::K3D::SpriteRecord>& sprites,
                           std::vector<GpuSpriteDraw>& draws, bool viewFog);
    std::unordered_map<const LyN::Particles::Emitter*, EmitterGpu> runtimeEmitterGpu;
    EmitterGpu emitterGpuMake(const LyN::Particles::Emitter& emitter, const LyN::K3D::SectorList& sectors, u32 drawMask,
                              LyN::K3D::Assets& assets);
    const EmitterGpu* emitterGpuFind(const LyN::Particles::Emitter* emitter) const;

    // Whether the view collects a particle system's item (0x47D820: its viewport bits, then its volume object
    // through its matrix against the volumes its sectors were reached through, 0xB70D30); its mesh items follow it
    bool particleItemSeen(const LyN::Particles::ParticleSystem& system, const LyN::K3D::SectorList& sectors) const;
    std::vector<LyN::K3D::SceneLight> probeClouds;  // active point clouds for the scene and run-time draws
    id<MTLBuffer> quadIndices;  // 6 per quad: 0 1 2, 0 2 3
    u32 quadIndexCapacity = 0;  // quads
    u32 itemCounter = 0;  // the last DrawItem::item handed out

    // One particle draw this frame: a batch of quads with one material layer.
    struct ParticleDraw {
        const LyN::Particles::ParticleBatch* batch;
        const GpuMaterial* material;
        const EmitterGpu* gpu;
    };

    // The particle systems whose item the view collects into the transparency list (0x47D820, 0x4A93C0: an item
    // goes into every list its flags name, whatever it draws this frame) but which have no draw in `draws` or in
    // the mesh draws: a system with no live particle is still an item of the list the sort counts
    std::vector<const LyN::Particles::ParticleSystem*> idleParticleItems(const std::vector<ParticleDraw>& draws,
                                                                         const std::vector<DrawItem>& meshDraws) const;

    // ---- SplashRabbids pipelines and the lights' per-light vectors (Forward.mm, Lights.mm) ----

    // SplashRabbids pipelines (rabbids/SfxMat.hlsl): forward by blend mode (0 = the refraction
    // composite, blend state 0), tech_OnlyRefract, tech_BackBufferCopy, tech_GBuffer
    id<MTLRenderPipelineState> sfxForward[kBlendModeSlots];
    id<MTLRenderPipelineState> sfxOnlyRefract;
    id<MTLRenderPipelineState> sfxCopy;
    id<MTLRenderPipelineState> sfxGBuffer;
    id<MTLDepthStencilState> depthLessEqualWrite;  // tech_BackBufferCopy: LESSEQUAL with depth writes (0x163C)
    std::vector<std::shared_ptr<SfxMaterial>> sfxMaterials;
    std::vector<f32> lightRadius;  // per light: the far radius (omni, spot), for picking forward lights
    std::vector<u32> lightRenderMask;  // per light: mu32_EditableRenderMask (0x4000 deferred list, 0x8000 forward list)
    std::vector<u8> lightMaskOf;  // per light: its light mask (LIG+0xAC), against the draws' .vii masks

    // This frame's forward light list (the per-view collection 0x4A93C0 fills view80+0x12AC): the
    // lights with render mask 0x8000 that reach the view, in collection order, as indices into
    // the frame's light buffer.
    struct ForwardCandidate {
        u32 index;
        LightBounds bounds;  // omni, spot (0x506800)
        u8 mask;  // the light's light mask
        u64 rank;  // its place in the view's collection (lightCollectionRank)
    };

    std::vector<LightBounds> lightBounds;  // per light (omni, spot): its bounding volume
    std::vector<ForwardCandidate> viewForward;
    const std::vector<GpuLight>* viewForwardLights = &lights;

    // The engine clocks (0x469930): the accumulated time (Trans_VS_Global.f4_Ambient.w) and the
    // UV modifiers' clock (0x5A58B0), both from the frame's clamped dt.
    f32 globalTime = 0;
    f32 uvClock = 0;

    // ---- The frame's lights, their tiled culling and the spot shadow maps' jobs (Lights.mm, Shadows.mm) ----

    std::vector<GpuLight> lights;

    // A one-light placeholder bound as the frame's light list when the frame has no lights (the shaders read
    // the list only up to the counts and indices of the frame's lights, none then). The frame's lights go in a
    // buffer of the frame's own, taken in encodeView (FrameBuffers)
    id<MTLBuffer> lightBuffer;
    id<MTLComputePipelineState> lightCullPass;
    id<MTLBuffer> tileMasks;  // cs_cull_lights' output: per 16x16 tile, a bit per light (debug.lightCulling)

    // A shadowed spot's shadow map, one slice each. The camera (0x49D6C0, 0x4B4290) is fixed; the
    // resolution and the fade (+0x98) follow the camera every frame (updateShadowLevels).
    struct ShadowJob {
        Gear::Mat4 viewProj;
        Gear::Mat4 proj;  // the camera's projection (viewProj = proj x view)
        Gear::Vec3 position;
        u32 light = 0;  // its GpuLight in lights
        i32 shaft = -1;  // its ShaftJob, if it draws one
        f32 lodDist = 0;  // mf_ShadowLodDist (+0xC4)
        u8 maxLevel = 0;  // +0x92
        f32 biasTexels = 0;  // bAD / 64 x tan(bigAlpha): / resolution = the bias +0xD4 (= +0xD8)
        u32 resolution = 0;  // this frame's, 0 when the light has no shadow map (+0x93 < 0, or the pool's none)
        i32 level = -1;  // +0x93: -1 none, else 0 to 2 (the pool it takes from)
        u32 wantedResolution = 0;  // what its level gives (updateShadowLevels), before the pool's answer
        bool lost = false;  // the pool had no map of its level for it this frame (assignShadowMaps)
        bool redraw = false;  // the resolution changed since the map was drawn
        f32 fade = 1;  // +0x98
        f32 shaftColor[4] = {};  // the shaft's f4_Color before the fade
        f32 shaftPerMultiplier[4] = {};  // the same for a multiplier of 1 (a scene light's changes)
        f32 zNear = 0;  // the camera's clip planes (far / 100, far)
        f32 zFar = 0;

        // The sectors the caster collection reaches (0x4B4150): traversed from this map's
        // light camera with its frustum, every frame (updateShadowCasters)
        LyN::K3D::SectorView sectors;
        u64 casterSignature = 0;  // which casters that keeps, and their LOD levels shown; a change redraws the map
        u64 placementSeen = 0;  // placementSeq when it last looked at the kept casters' placements

        // What the run-time casters would draw into it this frame (updateShadowRedraws): its camera and the kept
        // casters' draws, hashed; and the same when it was last drawn
        u64 signature = 0;
        u64 drawnSignature = 0;
        bool drawn = false;  // drawnSignature is a drawn map's
    };

    std::vector<ShadowJob> shadowJobs;

    // Lights an event track turns (Events/TrackList.h, the Ravens Flat disco lights): their axes at load
    // and how many loops of the track have been applied.
    struct SpinningLight {
        u32 light = 0;  // in lights
        i32 shadow = -1;  // its ShadowJob
        Gear::Vec3 axes[3];  // the object's X, Y and Z axes at load
        LyN::Events::EventSpin spin;
        f32 bigAlpha = 0;
        f32 farRadius = 0;
        i64 loops = -1;
    };

    std::vector<SpinningLight> spinningLights;
    std::vector<id<MTLTexture>> spotMasks;  // projected textures of shadowed spots (GpuLight.normalAtt.z - 1)
    id<MTLTexture> shadowMaps;
    bool shadowsDirty = false;

    // ---- The render options, the settings' sources and the noise texture (ViewSettings.cpp) ----

    RenderOptions options;
    std::vector<SettingsSource> sources;

    // setRenderParams: each block's settings as they were when the block was last resolved into the sources (by the
    // block's file key; emptied with the sources), and the keys it has handled in the current call
    std::unordered_map<u32, LyN::World::RenderSettings> resolvedBlocks;
    std::vector<u32> resolvedThisCall;

    // setRenderParams' view; `updated` false: the static mix of the sources applied at load
    LyN::K3D::RenderParamsManager::View renderParams;

    // k3d::Scene::renderParams' index -> the place of its volume in `sources` (-1: not a source)
    std::vector<i32> volumeSources;
    id<MTLTexture> noiseTexture;
    u32 frameIndex = 0;

    // [I] T21: render-frame stand-in for 0x529FF0's update frame stamp (also the frame of frameBuffers)
    u64 shFrameStamp = 0;

    // The buffers the frame makes for itself (palettes, particle, trail, effect and sprite vertices), recycled
    FrameBuffers frameBuffers;

    // The view's precomputed-light factors this frame (its settings' +0xB0..+0xBC, 0x480D30), which
    // the visual's update gives each render instance by its group (0x529FF0, the instance's +0xC0)
    // and its constants scale the lightmap's scale and offset or the SH by (0x5AF630)
    f32 precompFactors[kPrecompFactorSlots] = {1, 1, 1, 1};
    f32 precompFactor(const DrawItem& draw) const;
    static void scalePrecomp(DrawUniforms& uniforms, f32 factor);

    // ---- The GPU profiler and the benchmark runs' offscreen frames ----

    // ZD_PROFILE (debug.profile): made the first time it's on and kept, since the frames in flight
    // report to it; `profiler` is it while it's on, null otherwise
    std::unique_ptr<GpuProfiler> profilerStore;
    GpuProfiler* profiler = nullptr;

    // The benchmark runs' offscreen frames (bench_support.mm): the three targets standing in for the
    // window's three drawables and the command buffers still on the GPU
    id<MTLTexture> benchTargets[kBenchDrawableSlots] = {};
    id<MTLCommandBuffer> benchFlight[kBenchDrawableSlots] = {};
    u64 benchFrames = 0;

    // Every pass goes through these: a label for GPU captures, and timestamps when profiling.
#ifdef __OBJC__
    id<MTLRenderCommandEncoder> beginPass(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* descriptor,
                                          const char* label) {
        if (profiler) profiler->attach(descriptor, label);

        id<MTLRenderCommandEncoder> encoder = [commandBuffer renderCommandEncoderWithDescriptor:descriptor];
        encoder.label = @(label);
        return encoder;
    }

    id<MTLComputeCommandEncoder> beginCompute(id<MTLCommandBuffer> commandBuffer, const char* label) {
        id<MTLComputeCommandEncoder> encoder =
            profiler ? [commandBuffer computeCommandEncoderWithDescriptor:profiler->computePass(label)]
                     : [commandBuffer computeCommandEncoder];

        encoder.label = @(label);
        return encoder;
    }

    id<MTLBlitCommandEncoder> beginBlit(id<MTLCommandBuffer> commandBuffer, const char* label) {
        id<MTLBlitCommandEncoder> encoder =
            profiler ? [commandBuffer blitCommandEncoderWithDescriptor:profiler->blitPass(label)]
                     : [commandBuffer blitCommandEncoder];
        encoder.label = @(label);
        return encoder;
    }
#endif

    // ---- The debugging switches and the G-buffer's targets ----

    // The debugging switches read every frame (renderer.h: ZD_DEBUG_VIEW, ZD_SECTION_Z, ZD_TONEMAP,
    // ZD_NO_BLOOM, ZD_NO_SFX, ZD_NO_PARTICLES, ZD_NO_REFRACTION, ZD_NO_LIGHT_CULL, ZD_NO_FRUSTUM_CULL,
    // ZD_NO_SECTORS, ZD_LOG_SECTORS, ZD_LOG_ITEMS, ZD_SMOG_SCALE, ZD_SHOW_COLLISION, ZD_SHOW_NAVMESH,
    // ZD_NAVMESH_DEPTH, ZD_PROFILE), filled from the environment in the constructor
    DebugSettings debug;

    id<MTLTexture> albedoRT;
    id<MTLTexture> normalRT;
    id<MTLTexture> precompRT;
    id<MTLTexture> lightParamsRT;
    id<MTLTexture> depthRT;
    id<MTLTexture> hdrRT;
    id<MTLTexture> stencilRT;  // the G-buffer's stencil (kStencilFormat)

    // The G-buffer's draws: depthWrite, the stencil replaced by the draw's reference (DrawItem::stencil)
    id<MTLDepthStencilState> gbufferStencil;

    // The same without the depth test or depth writes, for a draw record whose mask lacks 0x4000 (the G-buffer
    // list's state 0: ALWAYS, no writes, 0x4BCD00, 0x5A6200)
    id<MTLDepthStencilState> gbufferStencilNoDepth;

    // The fog quad (0x4C3550, depth-stencil state mode 10 of variant 0, 0x518F50): no depth test or write, the stencil
    // tested EQUAL to the G-buffer's mark (bit 0) and kept
    id<MTLDepthStencilState> fogStencil;

    // The "Z Color buffer" pass (0x4CA3C0, step 5 of render_order.md): each G-buffer pipeline's twin that writes no
    // colour (makePipeline's depthPassTwin), by the pipeline it twins
    std::unordered_map<const void*, id<MTLRenderPipelineState>> depthPassPipelines;
#ifdef __OBJC__
    id<MTLRenderPipelineState> depthPassOf(id<MTLRenderPipelineState> gbufferPipeline) const {
        return depthPassPipelines.at((__bridge const void*)gbufferPipeline);
    }
#endif
    id<MTLTexture> copyRT;  // RenderTargetID_CopyBackBuffer: the scene under refracting objects
    id<MTLTexture> smogRT;  // smogBuffer (0x4BE2E0): per pixel the smog volumes' depth span and thickness

    // ---- The screen-space ambient occlusion (AmbientOcclusionBloom.mm) ----

    id<MTLTexture> aoPosRT;  // quarter-size work, full-size result; lazy
    id<MTLTexture> aoRT;
    id<MTLTexture> aoTempRT;
    id<MTLTexture> aoResultRT;
    id<MTLRenderPipelineState> aoPositionPass;
    id<MTLRenderPipelineState> aoComputePass;
    id<MTLRenderPipelineState> aoComputeAddPass;
    id<MTLRenderPipelineState> aoBlurPass;
    id<MTLRenderPipelineState> aoEdgePass;
    id<MTLRenderPipelineState> aoResolvePass;

    // ---- The light shafts and the smog (PostEffects.mm, Renderer.mm) ----

    // Volumetric shafts (lighting/lightShaft.hlsl): per spot with flags 0x240 and a shadow map
    struct ShaftJob {
        f32 world[16];
        f32 lightProj[16];
        f32 lightPos[4];  // lightPos.w: the shadow map's resolution
        f32 distFade[4];
        f32 color[4];

        // f4_ModParam: x the speed modulator (x the shaft clock at draw time), y the scale modulator x 4
        f32 modParam[4];
        u32 misc[4];
    };

    std::vector<ShaftJob> shaftJobs;
    std::vector<id<MTLTexture>> shaftShapes;  // per job, its light's shape texture (+0xD4) or nil
    std::vector<id<MTLTexture>> shaftMods;  // per job, its light's modulation texture (+0xD8) or nil
    std::vector<id<MTLSamplerState>> shaftShapeSamplers;  // their textures' own sampler states (nil: the default)
    std::vector<id<MTLSamplerState>> shaftModSamplers;

    // The shafts' modulation clock (DAT_00D944C8): on each frame that draws a shaft, before the
    // first one, it advances by a tenth of TIME's dt and wraps at 100 (0x4C8510). frameDt is the
    // last advance()'s dt.
    f32 shaftClock = 0;
    f32 frameDt = 0;
    id<MTLBuffer> shaftVertices;
    id<MTLBuffer> shaftIndices;
    u32 shaftIndexCount = 0;
    id<MTLRenderPipelineState> shaftPass;
    id<MTLRenderPipelineState> shaftBlurH;
    id<MTLRenderPipelineState> shaftBlurV;
    id<MTLRenderPipelineState> shaftComposite;
    id<MTLTexture> shaftRT;  // RenderTargetID_Shaft (w/4 x h/4, A2R10G10B10) and the blur's A8R8G8B8 temp
    id<MTLTexture> shaftTempRT;
    bool shaftsThisFrame = false;
    id<MTLRenderPipelineState> smogObjectsPass;
    id<MTLRenderPipelineState> smogFinalPass;
    std::vector<DrawItem> smogItems;  // SmogRabbids volumes (their thickness scale: debug.smogScale)

    // ---- The post chain's targets: depth, scene, remanence, bloom, DOF, lens (PostProcessing.mm) ----

    // the opaque scene's depth for soft edges (GBufferZRead), before the forward pass writes any
    id<MTLTexture> sceneDepthRT;

    // The depth the post chain reads: the G-buffer's (GBufferZRead), without the forward pass's
    // writes (refraction copies write depth): sceneDepthRT when it was copied this frame
    id<MTLTexture> postDepth;
    id<MTLTexture> sceneRT;  // tone-mapped scene, the post chain's source

    // Slot 17's downscaled scene (0x51C090), packed like the RGB10A2 scene: half, then quarter
    // size (bloomRT[0]). The bloom and DOF targets are A8R8G8B8, as on PC.
    id<MTLTexture> halfRT;

    // Remanence (slot 6, 0x5202E0): per view a half-size A8R8G8B8 accumulation buffer ("mpo_AccumulationBuffer", made
    // when the effect first runs and then kept), and the half-size scene of the last frame the downscaler kept for it
    // (0x51C460: while the effect was on); `remanenceTime` is the effect's +0x4C, the elapsed time up to the cap, which
    // the blend factor is, and `remanenceKept` the downscaler's +0x78 (the last run's mask had the effect)
    id<MTLTexture> remanenceAccum[kRemanenceViewSlots];
    id<MTLTexture> remanencePrev[kRemanenceViewSlots];
    f32 remanenceTime = 0;
    bool remanenceKept = false;
    id<MTLRenderPipelineState> remanenceFirst;
    id<MTLRenderPipelineState> remanenceBlend;
    id<MTLTexture> aaRT;  // the post chain's pass 0 (AA) and pass 1 outputs when more passes follow
    id<MTLTexture> postRT;
    id<MTLTexture> bloomRT[kBloomTargetSlots];  // quarter size: downscaled scene, then the brightpass/blur ping-pong
    id<MTLTexture> zoomBlurRT;  // quarter size, packed scene RGB and opacity
    id<MTLTexture> dofRT;  // half size: DOF_result, DOF_temp
    id<MTLTexture> dofTempRT;
    id<MTLTexture> lensRT;  // half size, A8R8G8B8: lens flares (0x4BAC30's po_TempBloomTex, format 0)
    u32 bloomWidth = 0;
    u32 bloomHeight = 0;
    int bloomResult = 0;  // which bloomRT holds the finished bloom
    bool bloomFeedbackPrev = false;  // feedback was on last frame (0x4BAC30 kept its bloom)
    id<MTLSamplerState> linearWrapSampler;

    // ZD_SRGB_COLOR_MAPS=1 also decodes the colour maps (the Wii U / gamma-pipeline look)
    bool srgbAllGammaTextures = false;
    bool firstLayerOnly = false;  // ZD_FIRST_LAYER=1 draws only the first active layer of each material (debug)
    u32 targetWidth = 0;
    u32 targetHeight = 0;

    // ---- Sector visibility and the per-light visibility (Scene.cpp, Lights.mm) ----

    // Sector visibility (K3D/Visibility.h, the view traversal 0x47DDD0): each frame the sectors
    // the camera reaches and through which volumes; an item (draw, light, particle system, lens
    // flare) shows only when one of its object's sectors is reached with it inside the volume
    // (0x47D820). ZD_NO_SECTORS=1 turns it off (debug.sectors); ZD_LOG_SECTORS=1 logs the camera's
    // sectors and what it sees whenever they change (debug.logSectors).
    const LyN::K3D::SectorSystem* sectorSystem = nullptr;
    LyN::K3D::SectorView sectorView;  // this frame's
    std::vector<LyN::K3D::SectorList> sectorLists{LyN::K3D::SectorList{}};  // DrawItem::sectors; 0 is sector 0 alone
    std::unordered_map<u32, LyN::K3D::SectorList> objectSectors;  // by object key: particles and flares
    std::vector<LyN::K3D::SectorList> lightSectors;  // per light in `lights`
    std::vector<u32> lightObjects;  // per light: its object (logs)
    std::string loggedHiddenLights;
    std::vector<i32> lightPair;  // per light: the sector pair (traversal order) it joins the view's lists through
    std::vector<u8> lightHidden;  // per light: not collected by the view this frame (its sectors, its viewports)

    // Per light: its item's viewport bits (+0x1C, the .lig's m_viewportVisibilityInitValue at its
    // reset, 0x505910), which the view's collection tests like a draw's (0x47D820: viewSees). Every
    // shipped light has 0xFFFF, so the minimap's picture in picture (0x100000) collects none
    std::vector<u32> lightViewports;
    std::vector<LyN::K3D::SectorList> flareSectors;  // per lens flare

    // ZD_LOG_ITEMS=1 (or =text: the items whose object's name contains it; debug.logItems): each
    // run-time item's parts as collected (LOD level, volume, G-buffer and shadow routes), whether
    // the main view draws each and why not, and whether each redrawn spot shadow map keeps it,
    // every frame
    bool logItem(u32 objectKey) const;
    void logItemDraw(const DrawItem& draw, const char* pass, const Frustum& frustum) const;
    std::string sectorStatus;
    std::string loggedSectors;

    bool sectorVisible(const DrawItem& draw) const { return sectorVisible(draw, sectorView, itemFarDistance(draw)); }

    // 0x47D820's far distance for an item of the view being drawn: the view's (DAT_00D93CA4), or the item's view distance
    // (+0x64) times the view's scale (+0x2F0) when that is less; the scale is set while a view with flag 8 is drawn
    // (itemViewScale), 0 for the others
    f32 itemFarDistance(const DrawItem& draw) const {
        if (itemViewScale <= 0 || depthCull.distance <= 0) return sectorView.farDistance;

        const f32 ownDistance = draw.viewDistance * itemViewScale;
        return ownDistance - sectorView.farDistance < 0.0f ? ownDistance : sectorView.farDistance;
    }

    // Where the view's collection takes a scene draw's item (0x47D820): the first pair of the traversal whose volume
    // holds it, then its place in that pair's sector array (K3D/SectorItems.h: sorted by view distance, equal ones in
    // the order the arrays were filled), for the lists' ties. kNoCollectionRank for a draw the arrays don't hold.
    u64 collectionRank(const DrawItem& draw) const;

    // The same for a particle system's item (its volume through its matrix, in its object's sectors)
    u64 collectionRank(const LyN::Particles::ParticleSystem& system, const LyN::K3D::SectorList& sectors) const;

    // The view being drawn's masks (its display entry's +0x374 / +0x378, the CAM view's displays
    // +0x16C / +0x170, 0x614B80): a draw is collected when its viewport bits hold every bit of the
    // first and none of the second (0x47D820). Zero both (no session: every draw)
    u32 viewRequired = 0;
    u32 viewExcluded = 0;

    // An item's viewport bits against them: every item the view collects is tested (0x47D820, the
    // sectors' lists hold the draws, the lights, the particle systems, the lens flares...). An item
    // whose file has none takes the render item's default, 0xFFFF (0x4C27D0's +0x88, 0x4D06D0's +0x1C)
    static constexpr u32 kItemViewports = 0xFFFF;
    bool viewSees(u32 viewports) const {
        return (viewports & viewRequired) == viewRequired && (viewports & viewExcluded) == 0;
    }

    bool viewShown(const DrawItem& draw) const { return viewSees(draw.viewports); }

    // A shadow map's caster: collected from the view being drawn (0x4B4150 runs 0x47DDD0 on the
    // current view, DAT_00D93DCC, with its masks: viewShown) in a sector the map reaches. (The second
    // mask's 0x40 for a light whose +0x91 is 2 or 3, 0x4B3F30, applies to no shipped light: T221)
    bool casterKept(const DrawItem& draw, const LyN::K3D::SectorView& sectors) const {
        return viewShown(draw) && sectorVisible(draw, sectors);
    }

    bool sectorVisible(const DrawItem& draw, const LyN::K3D::SectorView& view) const {
        return sectorVisible(draw, view, view.farDistance);
    }

    // Tested with the render instance's volume under its matrix, as the exe's (0x47D820 -> the volume class's vt+0x24:
    // the .geo's stored box through the item's matrix, scale included, 0xB70D30; K3D/VolumeTest.h) and the item's
    // far distance. A draw with no volume (a sprite pack's, a decal's) is tested as the sphere around its bounds. A
    // hidden item (its visual taken out of the visibility manager, 0x63F550) is in no view.
    bool sectorVisible(const DrawItem& draw, const LyN::K3D::SectorView& view, f32 farDistance) const {
        if (draw.hidden) return false;

        if (draw.cullVolume.kind != LyN::K3D::CullVolume::Kind::None)
            return view.accepts(sectorLists[draw.sectors], draw.cullVolume, farDistance);

        return view.accepts(sectorLists[draw.sectors], draw.center, draw.radius);
    }

    // ---- The level objects' placements and the scene's lights by object (Scene.cpp) ----

    // The level objects the engine's world runs (Renderer::setObjectPlacements, scene.mm): their
    // scene draws, found on their first placement, and what was applied to them last.
    struct PlacedObject {
        std::vector<DrawItem*> items;
        Gear::Mat4 transform;  // the matrix its draws have
        LyN::K3D::SectorList sectors;  // the sectors its draws are in
        u32 sectorList = 0;  // its own entry in sectorLists once its sectors changed (0: none yet)
        std::vector<u32> hidden;  // its hidden visuals
        std::vector<std::pair<u32, u32>> viewports;  // its visuals' viewport bits, as placed last
    };

    std::unordered_map<u32, PlacedObject> placedObjects;

    // The scene's omni items carried by a placed hierarchy child (door indicators).
    // Every shipped door-child light is omni; their .lig values stay fixed as the
    // hierarchy updates the item's position and sectors (0x62F250, 0x63F550).
    std::unordered_map<u32, std::vector<size_t>> placedOmniLights;

    // The static scene's registered lights still obey their level OBJ's render control.
    std::unordered_map<u32, std::vector<size_t>> placedStaticLights;

    // The scene's lens flares by their object (indices into flares): their registration and
    // intensity follow the object's lens flare modifiers (setObjectPlacements)
    std::unordered_map<u32, std::vector<size_t>> placedFlares;
    std::vector<u32> sceneLightMasks;

    // Per light: its .lig, its colour and the multiplier it's drawn with (the .lig's for a scene
    // light until its level object's light modifier changes it: setObjectPlacements, scene.mm)
    struct LightSource {
        u32 ligKey = 0;
        Gear::Vec3 rgb;
        f32 multiplier = 0;
    };

    std::vector<LightSource> lightSources;
    void staticLightMultiplierSet(size_t index, f32 multiplier);

    // The scene's lightmaps by .vii (its worlds' .lml entries: a visual instance's +0xC0), which a
    // run-time item drawing a level visual (a posed skin, a material animation) takes as the scene's
    // draw does (0x5297C0, visual_items.mm)
    struct LightmapKeys {
        u32 key = 0;  // the lightmap (an RNM entry's slot 1)
        u32 rnm[kRnmExtraMapSlots] = {};  // an RNM entry's slots 2 and 3
    };

    std::unordered_map<u32, LightmapKeys> viiLightmaps;

    // A render instance's lightmap set (0x5297C0): the plain lightmap, or the three RNM maps (all three or none), with
    // the constants (PS_LMScale / PS_LMOffset from the first, lmScale.w 1, or 2 for an RNM set) set in `du`
    struct LightmapSet {
        id<MTLTexture> lightmap = nil;  // plain, or RNM1
        id<MTLTexture> rnm[kRnmExtraMapSlots] = {nil, nil};  // RNM2, RNM3
    };

    LightmapSet lightmapSet(const LightmapKeys& keys, LyN::K3D::Assets& assets, DrawUniforms& drawUniforms);
    u64 placementSeq = 0;  // counts the draws setObjectPlacements has moved (DrawItem::placedAt)
    void setObjectPlacements(const std::vector<LyN::K3D::ObjectPlacement>& placements);
    void placeItem(DrawItem& draw, const Gear::Mat4& matrix);
    u32 sectorListIndex(const LyN::K3D::SectorList& sectorList);
    void updateSectors(const Camera& camera, const Gear::Mat4& viewProjection, f32 aspect, bool capture);

    // ---- Shader libraries and the helpers that make pipelines (Device.mm) ----

    // Shader libraries: one per shaders/<dir>/<name>.hlsl, as the game compiles each .fx on its
    // own (CMakeLists.txt builds shaders/<dir>/<name>.metallib in ZOMBI.app's Contents/Resources). Each
    // loads once, on its first function.
    std::string shaderDir;
    std::unordered_map<std::string, id<MTLLibrary>> shaderLibraries;

    id<MTLFunction> fn(const char* file, const char* name);
    id<MTLLibrary> shaderLibrary(const char* file);  // the library of shaders/<file>.hlsl
    id<MTLComputePipelineState> makeCompute(id<MTLFunction> function);
    id<MTLRenderPipelineState> makePipeline(id<MTLFunction> vertexFunction, id<MTLFunction> fragmentFunction,
                                            std::initializer_list<MTLPixelFormat> colorFormats,
                                            MTLPixelFormat depthFormat, MTLVertexDescriptor* vertexDescriptor,
                                            bool blend = false, MTLPixelFormat stencilFormat = MTLPixelFormatInvalid,
                                            bool depthPassTwin = false);
    id<MTLRenderPipelineState> makeDecalPipeline(id<MTLFunction> vertexFunction, MTLVertexDescriptor* vertexDescriptor,
                                                 u32 blendMode, u32 targets);
    id<MTLRenderPipelineState> makeSfxPipeline(id<MTLFunction> vertexFunction, id<MTLFunction> fragmentFunction,
                                               MTLPixelFormat color, u32 blendMode,
                                               MTLVertexDescriptor* vertexDescriptor);
    Impl(id<MTLDevice> metalDevice, const std::string& shaderDirectory);

#ifdef __OBJC__
    static MTLPixelFormat kDepthFormatMtl() { return metalPixelFormat(kDepthFormat); }
#endif

    // ---- Textures, videos, materials and their setup (Resources.mm, UserInterface.mm, PostProcessing.mm) ----

    id<MTLTexture> makeShadowMaps(u32 slices);
    void* makeShadowMapsOwned(u32 slices);  // for a plain C++ file, which takes the one reference (GpuRef::adopt)
    id<MTLTexture> uploadTexture(const LyN::K3D::TextureData& textureData, bool srgb = false);
    id<MTLTexture> texture(u32 texKey, LyN::K3D::Assets& assets);
    void* textureBorrowed(u32 texKey, LyN::K3D::Assets& assets);  // texture(), for a plain C++ file (GpuRef::borrow)
    id<MTLSamplerState> textureSampler(u32 texKey, LyN::K3D::Assets& assets);
    void* textureSamplerBorrowed(u32 texKey, LyN::K3D::Assets& assets);  // for a plain C++ file (GpuRef::borrow)
    void uploadVideoPlanes(VideoTexture& video, const LyN::Bink::Frame* frame);
    void encodeVideo(id<MTLCommandBuffer> commandBuffer);
    void encodeFullScreenVideo(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output, u32 width,
                               u32 height);
    void encodeBootImage(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output, u32 width, u32 height);

    // 0x4B8F70 -> 0x4B9C20: the view's border, two bars over its finished image (view_settings.mm)
    // Under the setting Fill the bars are measured on the safe area (the 16:9 rectangle retail draws into) of the
    // window-sized frame: `safeTop` and `safeHeight` in pixels; 0 for both (Letterbox): the whole frame
    void encodeBorder(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output, u32 width, u32 height,
                      u32 safeTop = 0, u32 safeHeight = 0);
    static bool neverInSceneColour(const LyN::K3D::MaterialLayer& layer);
    std::vector<int> drawnLayers(u32 mtaKey, LyN::K3D::Assets& assets);
    std::vector<const GpuMaterial*> refractionLayers(u32 mtaKey, LyN::K3D::Assets& assets);
    std::vector<const GpuMaterial*> ldrBloomLayers(u32 mtaKey, LyN::K3D::Assets& assets);
    std::vector<int> postProcessMaskLayers(u32 mtaKey, LyN::K3D::Assets& assets);
    std::vector<int> castShadowOnlyLayers(u32 mtaKey, LyN::K3D::Assets& assets);
    const GpuMaterial* gpuMaterial(u32 mtaKey, int layerIndex, LyN::K3D::Assets& assets);
    static void curveTable(const LyN::K3D::Curve* curve, f32 value, f32 table[3][4]);
    void setupSfx(GpuMaterial& material, const LyN::K3D::MaterialLayer& layer, LyN::K3D::Assets& assets);
    void updateSfx(SfxMaterial& material, f32 dt);
    void setupRefraction(GpuMaterial& material, const LyN::K3D::MaterialLayer& layer, LyN::K3D::Assets& assets);
    void setupProjector(GpuMaterial& material, const LyN::K3D::MaterialLayer& layer, LyN::K3D::Assets& assets);
    void setupSky(GpuMaterial& material, const LyN::K3D::MaterialLayer& layer, LyN::K3D::Assets& assets);
    void setupDecal(GpuMaterial& material, const LyN::K3D::MaterialLayer& layer, LyN::K3D::Assets& assets);

    // ---- The lights: environment lights, culling, the scene's and the run-time items' lights (Lights.mm) ----

    void addEnvLight(const LyN::K3D::SceneLight& sceneLight, LyN::K3D::Assets& assets);

    static bool isEnvLight(const GpuLight& light) {
        return light.misc[0] >= kEnvLightFirstType && light.misc[0] <= kEnvLightLastType;
    }

    static f32 lightReach(const GpuLight& light);
    static f32 boxReach(const GpuLight& light);
    void cullLights(id<MTLCommandBuffer> commandBuffer, const std::vector<GpuLight>& frameLights, const Camera& camera,
                    const Gear::Mat4& projection, u32 width, u32 height);
    static GpuLight makeLight(const LyN::K3D::Light& light, Gear::Vec3 position, Gear::Vec3 direction);

    // The frame's lights are the scene's (setLights, once) followed by the run-time objects'
    // registered light items (Renderer::setLightItems, collectLightItems every frame): `lights`
    // and its per-light vectors, the shadow jobs, the projected textures and the shafts start
    // with the scene's, `sceneLights` of each.
    struct SceneLightCounts {
        size_t lights = 0;
        size_t shadowJobs = 0;
        size_t spotMasks = 0;
        size_t shaftJobs = 0;
    } sceneLights;
    std::vector<LyN::K3D::LightItem> lightItems;
    LyN::K3D::Assets* assets = nullptr;  // setScene's, for the items' textures
    u32 shadowSlices = 1;  // shadowMaps' slices
    void recordLight(const LyN::K3D::SceneLight& sceneLight, const LyN::K3D::Light& light);
    void addLight(const LyN::K3D::SceneLight& sceneLight, const LyN::K3D::Light& light, LyN::K3D::Assets& assets);
    void collectLightItems();

    // ---- The run-time objects' visual items (VisualItems.mm) ----

    // The run-time objects' visual items (Renderer::setVisualItems; visual_items.mm): the
    // first-person body's parts, skinned with this frame's palettes. Their draws are made every
    // frame (collectVisualItems) into lists of their own, which the G-buffer and the spot shadow
    // maps draw after the scene's. A draw with a depth range (draw mask 0x100) draws with the
    // viewport's MaxZ below 1 (0x5A5B80), and the frame's depth readers then take a copy with the
    // range undone (zReadRT, encodeGBufferDepth).
    std::vector<LyN::K3D::VisualItem> visualItems;
    std::unordered_map<u32, GpuMesh> skinnedMeshes;  // by visual key: the skinned meshes' GPU data with blend
    std::vector<DrawItem> itemOpaque;
    std::vector<DrawItem> itemMask;
    std::vector<DrawItem> itemShadowSolid;
    std::vector<DrawItem> itemShadowMasked;
    std::vector<DrawItem> itemPostProcessMask;  // their active PostProcessMask layers (the post-process mask list)
    std::vector<DrawItem> itemBlend;  // their forward SplashRabbids, forward BasicRabbids and Projector layers
    std::vector<DrawItem> itemSfxOpaque;  // their SplashRabbids layers of blend mode 0 (tech_GBuffer)
    std::vector<DrawItem> itemDecals;  // their CrackDirt layers (tech_CrackDirt_GM), after the scene's
    size_t sceneSectorLists = 1;  // sectorLists' size after setScene (the items' lists come after)
    bool itemDepthRange = false;  // a drawn item has a depth range this frame
    id<MTLRenderPipelineState> gbufferOpaqueSkinned;
    id<MTLRenderPipelineState> gbufferMaskSkinned;
    id<MTLRenderPipelineState> gbufferMaskDxt1Skinned;
    id<MTLRenderPipelineState> shadowSkinned;
    id<MTLRenderPipelineState> shadowMaskSkinned;
    id<MTLRenderPipelineState> sfxForwardSkinned[kBlendModeSlots];  // SfxMat's FW_vs_Main_Skinning, by blend mode
    id<MTLRenderPipelineState> sfxGBufferSkinned;  // FW_vs_Main_Skinning with GM_ps_Main

    // basic.hlsl's FW_vs_Main_Skinning, by blend mode 1..4
    id<MTLRenderPipelineState> forwardBasicSkinned[kBlendModeSlots];

    // GM_vs_Main_Skinning's, as decalPipelines
    id<MTLRenderPipelineState> decalPipelinesSkinned[kDecalBlendSlots][kDecalTargetSlots];

    id<MTLRenderPipelineState> projForward[kBlendModeSlots];  // ProjectorMaterial's, by blend mode
    id<MTLRenderPipelineState> projForwardSkinned[kBlendModeSlots];

    // A Projector layer's draw in the forward pass (Projectors.mm)
    void drawProjector(id<MTLRenderCommandEncoder> encoder, const DrawItem& draw, const Camera& camera,
                       FrameStats& stats);
    id<MTLRenderPipelineState> gbufferDepthPass;  // zd/core/gbufferDepth.hlsl
    id<MTLRenderPipelineState> selfIllumGBuffer;  // a SelfIllum draw's G-buffer-shaped pipeline: its depth-pass twin
    id<MTLDepthStencilState> depthAlwaysWrite;  // its depth: always written
    MTLVertexDescriptor* skinnedVertexDescriptor;

    // The depth the G-buffer's readers take (GBufferZRead's): depthRT, or zFixRT when the frame
    // drew items with a depth range
    id<MTLTexture> zReadRT;
    id<MTLTexture> zFixRT;
    void collectVisualItems(f32 cameraDepthFactor);
    const GpuMesh* uploadSkinnedMesh(u32 key, const LyN::K3D::RenderMesh& mesh);

    // A run-time item's draw: drawItem, with the blend stream and palette of a skinned one and its
    // depth range over the viewport `w` x `h`.
    // `y0`: the viewport's top (a sun cascade's place in its atlas)
    void drawVisualItem(id<MTLRenderCommandEncoder> encoder, const DrawItem& draw, FrameStats& stats, bool bindTextures,
                        u32 w, u32 h, u32 y0 = 0);
    void encodeGBufferDepth(id<MTLCommandBuffer> commandBuffer);

    // ---- The texture projectors (Projectors.mm) ----

    // The texture projectors (Projectors.mm, the pass 0x4BD490; docs/gameplay/gore.md 6.3):
    // setTextureProjectors' copy, painted into the albedo and the light parameters after the
    // CrackDirt decals, before the lights
    std::vector<LyN::K3D::TextureProjector> textureProjectors;
    id<MTLRenderPipelineState> textureProjectionPass;
    id<MTLSamplerState> textureProjectionSampler;  // sampler state 8: bilinear, address 4

    // The stencil volume's draws (core/utils.fx tech_QuadStencil and tech_GeomStencil, colour
    // writes off) and their depth-stencil states: (0, 6) the rectangle's bit 0x02 cleared,
    // (1, 7) the volume inverting it where its faces fail the depth test, (0, 5) the projection's
    // test (0x4ABA00's table, renderer +0x14FC)
    id<MTLRenderPipelineState> quadStencilPass;
    id<MTLRenderPipelineState> geomStencilPass;
    id<MTLDepthStencilState> stencilClearVolume;
    id<MTLDepthStencilState> stencilVolume;
    id<MTLDepthStencilState> stencilProjection;
    id<MTLBuffer> boxMeshVertices;  // the renderer's box mesh (+0x2F48, 0x4CE130(2.0))
    id<MTLBuffer> boxMeshIndices;
    void setupTextureProjection();
    void setTextureProjectors(const std::vector<LyN::K3D::TextureProjector>& projectors);
    void encodeTextureProjection(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms,
                                 const Gear::Mat4& viewProjection, FrameStats& stats);

    // ---- The forward lights, the view's settings and the debug pick (PostEffects.mm, Lights.mm, ViewSettings.cpp) ----

    void buildShaftMesh();
    void collectForwardLights(const std::vector<GpuLight>& frameList, const Frustum& frustum);

    // `box`: the draw's volume is a box, tested as its world box (0x4CF280's path with the volume flag +4 bit 0 clear,
    // the lights' vt+0x4C); without, the bounding sphere (center, radius)
    ForwardLights pickForwardLights(Gear::Vec3 center, f32 radius, u8 lightMask, const Gear::Vec3* box = nullptr) const;

    // The pick for a scene draw: its box when it has one, else its bounding sphere
    ForwardLights pickForwardLightsFor(const DrawItem& draw) const;
    void setLights(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets);
    static bool isBlank(const LyN::K3D::TextureData& textureData);
    ViewSettings resolveSettings(const LyN::World::RenderSettings& renderSettings, LyN::K3D::Assets& assets);
    void setViewSettings(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets);
    static ViewSettings neutralSettings();
    static f32 volumeWeight(const SettingsSource& volume, Gear::Vec3 point);

    struct Weighted {
        const SettingsSource* src;
        f32 w;
    };

    static f32 layerWeights(std::vector<Weighted>& volumes);

    static f32 lerp(f32 from, f32 to, f32 t) { return from + (to - from) * t; }
    static u32 lerpBytes(u32 from, u32 to, f32 t);
    static void blendGroup(u32 group, const ViewSettings& from, const ViewSettings& to, f32 amount, ViewSettings& out,
                           const ViewSettings& neutral);
    static void compositeGroup(u32 group, const std::vector<Weighted>& volumes, ViewSettings& composite);

    // The settings of the view being drawn (viewIndex: its CAM view, 0 the TV's) at its camera `p`
    ViewSettings settingsAt(Gear::Vec3 position);
    void settingsFromFades(ViewSettings& settings, f32* coverage, int* winnerPriority);
    ViewSettings blockSettings(u32 key, const std::vector<LyN::K3D::RenderParamsManager::Share>& shares, u32 group,
                               const ViewSettings& base, const ViewSettings& neutral);
    ViewSettings originSettings(const LyN::K3D::RenderParamsManager::Origin* origin, u32 group,
                                const ViewSettings& base, const ViewSettings& neutral);
    void settingsFromSources(Gear::Vec3 position, ViewSettings& settings, f32* coverage, int* winnerPriority);
    u32 viewIndex = 0;  // the view being drawn's index (encodeDisplayView's display entry's)
    void makeNoiseTexture();

    // ---- The debug pick, the collision and navmesh overlays (Debug.mm) ----

    // ZD_PICK=x,y (with --screenshot): every draw visible at that pixel after the frame, nearest
    // opaque surface and the transparent draws in front of it, in draw order.
    const LyN::BigFile::Library* library = nullptr;
    MTLVertexDescriptor* gbufferVertexDescriptor;
    id<MTLRenderPipelineState> pickPipeline;
    void pick(const Camera& camera, u32 width, u32 height, u32 x, u32 y, const std::vector<DrawItem>& extra);
    void pickWithMeshParticles(const Camera& camera, u32 width, u32 height, u32 x, u32 y);

    // ZD_SHOW_COLLISION (debug.mm, debug.collision): COB and live MOTION shapes over the finished
    // frame. 0 off, 1 depth-tested, 2 through everything. COB geometry is cached; its placement
    // and the dynamic shapes are read each enabled frame.
    const LyN::CollisionObject::World* collisionWorld = nullptr;
    const LyN::MotionLibrary::World* dynamicCollisionWorld = nullptr;
    bool collisionBuilt = false;
    bool ensureCollision();
    struct CollisionMesh {
        id<MTLBuffer> vertices;  // three per triangle, mesh space, with the face's tint
        u32 count = 0;
        f32 model[16];  // the COB object's matrix
        size_t instanceIndex = 0;  // current COB placement; no cached object pointer
    };

    std::vector<CollisionMesh> collisionMeshes;
    CollisionMesh dynamicCollisionMesh;  // rebuilt from live shapes only while col_show is enabled
    id<MTLRenderPipelineState> collisionPipeline;
    id<MTLDepthStencilState> collisionDepthTest;
    id<MTLDepthStencilState> collisionDepthAlways;
    void setCollision(const LyN::CollisionObject::World* world);

    // ZD_SHOW_NAVMESH (debug.mm, debug.navMesh and navLayer): a navmesh layer's triangles and a
    // path over the finished frame, with the collision overlay's pipeline; built the first frame
    // they're drawn, and again for another layer or path
    const LyN::Pilot::NavMeshManager* navMeshes = nullptr;
    std::vector<Gear::Vec3> navPathPoints;
    u64 navActorRevision = 0;
    i64 navBuiltLayer = -1;  // the layer navMesh holds, -1 none
    CollisionMesh navMesh;
    CollisionMesh navPath;
    void setNavMesh(const LyN::Pilot::NavMeshManager* meshes, const std::vector<Gear::Vec3>& path);
    bool ensureNavMesh();
    void encodeNavMesh(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output, const Camera& camera,
                       u32 width, u32 height);
    bool makeCollisionPipeline();

    // ---- FIRe, STR and the host's overlays over the finished frame (UserInterface.mm) ----

    // The FIRe players over the frame, in order (fire.mm, Renderer::setFire)
    std::vector<FireRecording> fireRecorded;  // their draws (FrameSubmission::fireRecorded)
    std::vector<LyN::Strings::Entry> stringEntries;  // STR's strings of the frame (FrameSubmission::stringEntries)

    // The later display entries (Renderer::setDisplays)
    std::vector<Renderer::Display> displays;
    std::unique_ptr<FirePass> firePass;

    // The FIRe device, made on first use (the loader's prewarm, or the first display)
    FirePass& fireDevice();

    // The loader's prewarm makes the pipelines FIRe draws with, one a call: true once they are all made (they
    // are the same for every level state, so once is enough)
    bool prepareFirePipelines();
    bool firePrepared = false;
    static constexpr f32 kFullRect[4] = {0, 0, 1, 1};

    // The players over the frame in a view's rectangle of the window (x, y, width, height)
    void encodeFire(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output, u32 width, u32 height,
                    std::span<const FireRecording> players, const f32 rect[4], const f32* clip = nullptr,
                    const EdgeMargins* margins = nullptr);
    id<MTLRenderPipelineState> strPipeline;

    // STR's 2D text of a viewport in its view's rectangle (view 0's: the whole window). Under the setting Fill,
    // `rect` is the safe area, `layoutSize` its size in pixels (the text is laid out for it, not for the window) and
    // `scissor` the whole window (the menu pointer draws outside the safe area)
    void encodeStr(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output, u32 width, u32 height,
                   u32 viewport = 0, const f32 rect[4] = kFullRect, const u32* layoutSize = nullptr,
                   const f32* scissor = nullptr, const Gear::Mat4* worldToClip = nullptr);

    // The host's drawing over the finished frame (Renderer::setOverlay: the developer console)
    Renderer::Overlay overlay;
    Renderer::Overlay debugOverlay;  // Renderer::setDebugOverlay: the developer features' text
    Renderer::Overlay consoleOverlay;  // Renderer::setConsoleOverlay: the developer console (ZD_CONSOLE)
    std::function<void()> overlayPrepare, debugOverlayPrepare,
        consoleOverlayPrepare;  // their prepare steps (snapshotLive)
    void encodeCollision(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output, const Camera& camera,
                         u32 width, u32 height);

    // ---- The scene's set-up, the LOD sets and the AO's compute passes (Renderer.mm, Scene.cpp) ----

    void setScene(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets);
    bool prepareSceneResources(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets, u64 generation);

    // A LOD set's instance: its box in the world, its levels, and the level shown (0x537810).
    struct LodGroup {
        Gear::Vec3 center;  // the set's box centre, in the world
        f32 halfDiagonal = 0;  // half the box's diagonal, in the world
        f32 distances[kLodLevelSlots] = {};  // where level i takes over from level i - 1
        bool levels[kLodLevelSlots] = {};
        u8 current = 0;
        bool castsShadow = false;
    };

    std::vector<LodGroup> lodGroups;

    bool updateLods(Gear::Vec3 camera, f32 fovY);

    // The AO's compute passes (0x51A6B0) into aoResultRT, for ZD_AO_LYNGAME only (ZOMBI skips them)
    void encodeAmbientOcclusion(id<MTLCommandBuffer> commandBuffer, const Camera& camera,
                                const FrameUniforms& frameUniforms, u32 width, u32 height);

    bool lodShown(const DrawItem& draw) const {
        return draw.lodGroup < 0 || lodGroups[draw.lodGroup].current == draw.lodLevel;
    }

    f32 viewFovY = kViewFovYDefault;  // the main camera's vertical field of view (camera +0x84), for the LOD measure

    // ---- One item's draw, the per-draw constants, the pass matrices (Scene.cpp, FrameBuffers.mm) ----

    void addInstance(const LyN::K3D::DrawInstance& instance, u32 meshKey, const std::vector<u32>& partMaterials,
                     const std::vector<u8>& partNoMaterial, i32 lodGroup, u8 lodLevel, LyN::K3D::Assets& assets);
    id<MTLTexture> makeTarget(MTLPixelFormat format, u32 width, u32 height);
    void ensureTargets(u32 width, u32 height);
    static bool litForward(const DrawItem& draw);
    static void setForwardLights(DrawUniforms& uniforms, const ForwardLights& forwardLights, bool boxEnv);

    // `precomp`: the draw's precomputed-light factor (precompFactor)
    SfxUniforms sfxUniforms(const SfxMaterial& material, const DrawUniforms& drawUniforms,
                            const ForwardLights& forwardLights, bool viewFog, f32 precomp = 1) const;
    void bindSfx(id<MTLRenderCommandEncoder> encoder, const SfxMaterial& material, const SfxUniforms& uniforms,
                 id<MTLTexture> lightmap, id<MTLTexture> copy);
    id<MTLTexture> forwardEnvMap(u32 lightPlusOne) const;
    static void setCull(id<MTLRenderCommandEncoder> encoder, const DrawItem& draw);

    // The view the draws go to, as projection x view in double: each draw's position transform is
    // its model matrix combined with it on the CPU, as the game's VS_Object_param.m_matWorldViewProj
    // (CommonReg.fxh GET_INSTANCE_POS*), so the vertex shader never works with world coordinates
    // hundreds of metres out. Transforming to the world first and then by the view-projection on
    // the GPU loses about a centimetre of depth at 13 m (the near plane is 0.03), enough for a
    // decal a few millimetres off its wall to fight with the surfaces around it as the camera moves.
    f64 passViewProj[16] = {};

    void setPassViewProj(const Gear::Mat4& proj, const Gear::Mat4& view);
    void worldViewProj(const f32 model[16], f32 out[16]) const;
    void passInverseViewProj(f32 out[16]) const;

    // For a caller that sets textures and the skinning's vertex slots on the encoder itself first (the
    // G-buffer pass, the sun's map, the refraction pass); drawIndexedCached for one that sets all through
    // EncoderState (encoder_state.h)
    void drawIndexed(id<MTLRenderCommandEncoder> encoder, const DrawItem& draw, FrameStats& stats);
    void drawIndexedCached(id<MTLRenderCommandEncoder> encoder, const DrawItem& draw, FrameStats& stats);
    void drawItems(id<MTLRenderCommandEncoder> encoder, const std::vector<DrawItem>& items, FrameStats& stats,
                   bool bindTextures, const Frustum* frustum = nullptr);
    bool visible(const Frustum& frustum, const DrawItem& draw) const;
    void drawItem(id<MTLRenderCommandEncoder> encoder, const DrawItem& draw, FrameStats& stats, bool bindTextures);

    // ---- The post chain's passes: downscale, remanence, DOF, bloom, lens flares ----

    template <typename QuadPass>
    void encodeDownscale(QuadPass& quadPass, id<MTLTexture> source);

    // Slot 6 (0x5202E0): the half-size accumulation draw, from this frame's half-size scene (halfRT) and the last one's
    void encodeRemanence(id<MTLCommandBuffer> commandBuffer, FrameUniforms& frameUniforms, const ViewSettings& vs,
                         bool prevKept);
    template <typename QuadPass>
    void encodeDof(QuadPass& quadPass, const ViewSettings& vs);

    // afterBrightpass runs between the brightpass and the blurs (the LDR bloom batch buffer is added there)
    template <typename QuadPass, typename AfterBrightpass>
    void encodeBloom(QuadPass& quadPass, const ViewSettings& vs, AfterBrightpass&& afterBrightpass);
    id<MTLTexture> rawTexture(u32 texKey, LyN::K3D::Assets& assets);
    id<MTLTexture> restoredDirt(u32 texKey, LyN::K3D::Assets& assets);
    void placeLensFlare(GpuLensFlare& flare, const Gear::Mat4& matrix);
    void setLensFlares(const LyN::K3D::Scene& scene, LyN::K3D::Assets& assets);
    void encodeLensFlareQueries(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms);
    bool encodeLensFlares(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms,
                          const Gear::Mat4& viewProjection, const Camera& camera, u32 width, u32 height);
    void advance(f32 dt);
    static constexpr f32 kMaxFrameTime = 0.16666667f;

    // ---- The forward pass, the LDR bloom batch, the post-process mask and the refraction pass (Forward.mm, ...) ----

    void encodeForward(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms, const Camera& camera,
                       const Frustum& frustum, id<MTLBuffer> frameLights, const std::vector<DrawItem>& meshBlend,
                       const std::vector<ParticleDraw>& particleDraws, id<MTLBuffer> particleVertices,
                       const std::vector<TrailDraw>& trailDraws, id<MTLBuffer> trailVertices,
                       const std::vector<EffectDraw>& effectDraws, id<MTLBuffer> effectVertices,
                       const std::vector<GpuSpriteDraw>& spriteDraws, id<MTLBuffer> spriteVertices, FrameStats& stats);

    // The pass "End final shading" (FinalShading.mm): the SelfIllum layers of the list +0x74C, after the lights and
    // before the fog
    void encodeFinalShading(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms,
                            id<MTLBuffer> frameLights, const std::vector<const DrawItem*>& items, FrameStats& stats);

    // The LDR bloom batch buffer (AmbientOcclusionBloom.mm): drawn before the bloom's brightpass, added to its result
    bool encodeLdrBloomBatch(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms,
                             const Frustum& frustum, const ViewSettings& vs);
    void encodeLdrBloomComposite(id<MTLCommandBuffer> commandBuffer, id<MTLTexture> target);

    // The post chain's mask pass (PostProcessing.mm, 0x4B8950): draws the mask list into PostProcessMaskTex when the
    // colour remap, box blur or fullscreen colour run and a mask object is in view, and says which of them read it
    // (fu.mask) and which the mask leaves out. Returns whether the texture exists
    bool encodePostProcessMask(id<MTLCommandBuffer> commandBuffer, FrameUniforms& frameUniforms, const Frustum& frustum,
                               const ViewSettings& vs, u32 width, u32 height);
    void setupPostProcessMask(GpuMaterial& material, const LyN::K3D::MaterialLayer& layer, LyN::K3D::Assets& assets);
    void setupLdrBloom(GpuMaterial& material, const LyN::K3D::MaterialLayer& layer, LyN::K3D::Assets& assets);
    bool encodeRefraction(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms,
                          const Frustum& frustum, const std::vector<DrawItem>& meshItems,
                          const std::vector<ParticleDraw>& particleDraws, id<MTLBuffer> particleVertices,
                          FrameStats& stats);

    // ---- Particles, mesh particles and the spinning lights (Particles.mm, Shadows.mm) ----

    void drawParticles(id<MTLRenderCommandEncoder> encoder, const ParticleDraw& draw, id<MTLBuffer> vertices,
                       FrameStats& stats);
    id<MTLBuffer> buildParticles(const Camera& camera, std::vector<LyN::Particles::ParticleVertex>& vertices,
                                 std::vector<LyN::Particles::ParticleBatch>& batches, std::vector<ParticleDraw>& draws,
                                 std::vector<ParticleDraw>& refractionDraws);
    bool collectParticleQuads(const Camera& camera, std::vector<LyN::Particles::ParticleVertex>& vertices,
                              std::vector<LyN::Particles::ParticleBatch>& batches, std::vector<ParticleDraw>& draws,
                              std::vector<ParticleDraw>& refractionDraws, u32& maxQuads);
    const GpuMesh& uploadMesh(u32 key, const LyN::K3D::Assets::Mesh& mesh);
    void setupMeshParticles(EmitterGpu& gpu, const LyN::Particles::Emitter& emitter, LyN::K3D::Assets& assets);
    void buildMeshParticles(std::vector<DrawItem>& opaqueOut, std::vector<DrawItem>& maskOut,
                            std::vector<DrawItem>& blendOut, std::vector<DrawItem>& sfxOpaqueOut,
                            std::vector<DrawItem>* refractionOut = nullptr);
    void setParticles(const LyN::Particles::ParticleWorld* world, LyN::K3D::Assets& assets);
    void setRuntimeParticles(const std::vector<LyN::Particles::ParticleItem>& items);
    void updateSpinningLights(f32 time);

    // ---- The spot shadow maps' levels, casters and redraws (Shadows.mm) ----

    void updateShadowLevels(Gear::Vec3 camera);
    void updateShadowCasters();

    // Which maps the run-time casters (the items' visuals, SplashRabbids casters) make draw again this frame
    void updateShadowRedraws();
    u64 shadowItemHash(const DrawItem& draw) const;
    u64 shadowSfxHash(const SfxCaster& caster) const;
    std::vector<u64> itemShadowSolidHash;  // (scratch: updateShadowRedraws)
    std::vector<u64> itemShadowMaskedHash;
    std::vector<u64> shadowSfxHashes;
    bool shadowLightCollected(const ShadowJob& job) const;

    // The spot shadow maps' pool (ShadowPool.cpp; K3D/ShadowMapPool.h): a new update tick and draw frame, then each
    // shadowed spot of the view's deferred list in collection order takes a map of its level or is left without
    void assignShadowMaps(const Frustum& frustum);
    u64 lightCollectionRank(size_t light) const;
    void applyShadowResolutions();
    LyN::K3D::ShadowMapPool shadowPool;
    std::string loggedShadowPool;
    void lightSwitchedOn(size_t index);

    // Each map is drawn into the top-left resolution x resolution corner of its slice; the lookups
    // clamp to that corner, as the original's clamp sampler (sampler state 13: bilinear, compare) does
    // on its own texture. The spot shadow bias (0x4B4290 -> 0x5A8770, shadowMap.fx
    // vs_Main_ShadowMapDB): the casters move away from the light by 15 x +0xD4 of their distance to
    // it (c9.x = +0x200 x 3, with +0x200 = +0xD4 x 5), plus a slope-scaled depth bias of +0xD8; the
    // lookups compare without any bias. The other term, max'd with it, is 2e-5 of the caster's view
    // depth from the player's camera (c9.w = +0xDC x 0.2): it only wins beyond ~200 m and would tie
    // the maps to the camera, so it's left out. The per-draw factor both are scaled by (0x5A6580:
    // the element's times the instance's) isn't traced; taken as 1.
    struct ShadowUniforms {
        f32 viewProj[16];
        f32 light[4];  // xyz: the light's position, w: the relative push away from it
        f32 ortho[4];  // the sun's cascades: xyz the light's direction, w 1 (sun.mm); 0 for spots
        f32 cameraZ[4];  // the player's camera view-depth row (the ortho bias's view distance)
        f32 bias[4];  // c9 of the ortho bias: x the least push, w per metre of view depth
    };

    // rabbids/SfxMat.hlsl SfxShadowUniforms: a SplashRabbids caster's constants
    struct SfxShadowUniforms {
        f32 viewProj[16];
        f32 light[4];
        u32 mode[4];
        f32 time[4];
        f32 ortho[4];
        f32 cameraZ[4];
        f32 bias[4];
    };

    void renderShadowMaps(id<MTLCommandBuffer> commandBuffer, FrameStats& stats);

    // ---- The sun: its cascades, shadow buffer and screen mask (Shadows.mm) ----

    // The view's sun (sun.mm): a type-9 light, drawn only when it's the view's (0x4AEF60, 0x4B0330),
    // with its four cascades (0x49DA40) drawn into the sun shadow buffer (0x49C210 type 3: 512 x
    // 2048) and its shadow mask (0x4AFB60) drawn over the screen. The candidates are the scene's
    // suns (rendered from load; their objects' placements switch and scale them) and the registered
    // light items' (a level light a script renders, SUN_Thunder).
    struct SunCandidate {
        LyN::K3D::SceneLight placed;
        f32 multiplier = 0;  // LIG +0xB0 now
        u32 flags = 0;  // LIG +0xA4 now
        bool visible = true;  // its object shows its lights (a scene sun's, setObjectPlacements)
    };

    std::vector<SunCandidate> sceneSuns;  // setLights

    // sun.mm's SunLightConsts and SunShadowConsts (lighting/deferredLight.hlsl, include/Shadows.hlsli)
    struct SunLightConsts {
        f32 dir[4];
        f32 color[4];
        u32 flags[4];
    };

    struct SunShadowConsts {
        f32 toLightSpace[3][4];
        f32 projScale[2][4];
        f32 vpOffset[2][4];
        f32 vpValidMad[4];
        f32 vpOffset12[4];
        f32 vpOffset34[4];
        f32 jittering1[4];
        f32 jittering2[4];
        u32 viewports[4];
    };

    // A cascade of the sun's shadow buffer (its 0x140-byte record, +0x5C): its view, its ortho
    // box, its viewport and its caster bias
    struct SunCascade {
        Gear::Mat4 view;  // +0x00: the light's view (rows X, Z, Y, 0x506E10)
        f32 left = 0;  // +0xF4.. +0x100, +0xEC, +0xF0
        f32 right = 0;
        f32 bottom = 0;
        f32 top = 0;
        f32 zNear = 0;
        f32 zFar = 0;
        f32 texScale[2] = {};  // +0x80 / +0x94, +0xB0 / +0xB4: ortho NDC -> atlas
        f32 texOffset[2] = {};
        f32 projScale[2] = {};  // +0x10C / +0x110, +0x114 / +0x118
        f32 projOffset[2] = {};
        f32 biasBase = 0;  // +0xD4, +0xD8, +0xDC
        f32 biasSlope = 0;
        f32 biasDist = 0;
        f32 sizeThreshold = 0;  // +0x11C: the casters' least view distance (renderSunShadowMap)
        u32 viewportY = 0;  // +0xC4 (x +0xC0 is 0; width and height +0xC8, +0xCC)
        Gear::Mat4 viewProj;  // ortho x view, for the casters
        LyN::K3D::SectorView sectors;  // its caster collection (0x4B4150)
    };

    struct SunState {
        bool drawn = false;  // this frame has a view's sun in the deferred list
        bool shadowed = false;  // ... with its shadow (flag 0x40, 0x4B4950 found a buffer)
        SunCandidate light;
        SunLightConsts consts{};
        SunShadowConsts shadow{};
        SunCascade cascades[kSunCascadeSlots];
        u32 cascadeCount = 0;
        bool update[kSunCascadeSlots] = {};  // +0x6C: the cascades redrawn this frame
        u32 rotation = 0;  // +0x70: the round-robin of the cascades not redrawn every frame
        id<MTLTexture> map;  // RenderTargetID_ShadowMap of the sun buffer: 512 x 2048 depth
        id<MTLTexture> mask;  // RenderTargetID_DS2LightingShadow: the screen's shadow mask
        id<MTLTexture> miniShadow;  // "Sun mini shadow": the mask's quarter-size pass (0x4B4BA0)
        id<MTLTexture> miniEdge;  // "Sun mini stencil": its edges (tech_SunLR_Edge)
    } sun;
    static constexpr u32 kSunShadowWidth = 512;  // 0x49C210, type 3
    static constexpr u32 kSunShadowHeight = 2048;
    id<MTLRenderPipelineState> sunMaskPass;  // lighting/shadowFiltering.hlsl
    id<MTLRenderPipelineState> sunLRShadowPass;  // the quarter-size pass's four draws (ps_Main_SunLR_*)
    id<MTLRenderPipelineState> sunLREdgePass;
    id<MTLRenderPipelineState> sunLRCopyPass;
    id<MTLRenderPipelineState> sunLRRefinePass;
    id<MTLRenderPipelineState> sunClearPass;  // a cascade viewport's depth clear (lighting/shadowMap.hlsl)
    void pickSun(const Camera& camera);  // the view's sun this frame (0x505A40)
    void setupSunShadow(const Camera& camera, f32 aspect);  // 0x49DA40, 0x4B3BF0
    void renderSunShadowMap(id<MTLCommandBuffer> commandBuffer, const Camera& camera,
                            FrameStats& stats);  // 0x4B3F30 -> 0x4B3A90
    void encodeSunShadowMask(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms, u32 width,
                             u32 height);  // 0x4AFB60

    // ---- Culling by distance, the captures' targets, the environment lights' capture ----

    // The far culling of a capture view (0x47E0A0, 0x4A5B70): an object whose box lies entirely
    // beyond min(view +0x358, far - near) x 1.05 along the view axis isn't collected. The main
    // view's +0x358 is 100000 (0x475BE0), so only captures (+0x358 = the light's distance) use it.
    struct DepthCull {
        f32 distance = 0;  // 0: off
        Gear::Vec3 origin;
        Gear::Vec3 axis;
    } depthCull;

    // The view's object distance scale (view +0x2F0, 0x47C7B0) while a view with the items' own view
    // distances on (visibility flag 8: the main view, the minimap's and an environment capture, not a
    // shadow map's caster collection) is drawn: min(projection _11, _22) x 0.6553853 x the settings'
    // +0xE0 / 100 for a perspective view; 0 off
    f32 itemViewScale = 0;
    f32 objectDistanceScale = 1;  // the settings' +0xE0 / 100 (view +0x2F0 of an orthographic view)

    // 0x47D820: an item's far distance is min(the view's, its +0x64 x the view's scale); it is
    // collected when its volume isn't entirely beyond that along the view axis from the near plane
    bool itemBeyondView(const DrawItem& draw) const;

    std::vector<u32> envSlot;  // per light, this frame: its slot in frameEnvMaps + 1 (0: not drawn)
    u32 envSlotOf(u32 light) const { return light < envSlot.size() ? envSlot[light] : 0; }

    // The scene's targets at another size, for the captures: swapped with the view's while a
    // capture draws (encodeScene only uses these).
    struct SceneTargets {
        id<MTLTexture> albedo;
        id<MTLTexture> normal;
        id<MTLTexture> precomp;
        id<MTLTexture> lightParams;
        id<MTLTexture> depth;
        id<MTLTexture> hdr;
        id<MTLTexture> copy;
        id<MTLTexture> smog;
        id<MTLTexture> shaft;
        id<MTLTexture> shaftTemp;
        id<MTLTexture> sceneDepth;
        id<MTLTexture> stencil;
    } captureTargets;
    void swapSceneTargets(SceneTargets& targets);
    void prepareEnvLights(id<MTLCommandBuffer> commandBuffer, const Camera& camera, u32 width, u32 height,
                          const ViewSettings& vs, FrameStats& stats);
    static void envFaceAxes(u32 face, Gear::Vec3& right, Gear::Vec3& up, Gear::Vec3& forward);

    // lighting/environmentLight.hlsl EnvFaceUniforms
    struct EnvFaceUniforms {
        f32 axisX[4];
        f32 axisY[4];
        f32 axisZ[4];
        f32 filter[4];
        f32 envColor[4];
        f32 contSat[4];
        u32 size[4];
    };

    void captureEnvLight(id<MTLCommandBuffer> commandBuffer, const EnvLight& envLight, id<MTLTexture> target,
                         const ViewSettings& vs, FrameStats& stats);

    // ---- The frame: encode, the views, the scene and the post chain, the offscreen renders (Renderer.mm) ----

    // What the host set since the last frame (Renderer::set*, FrameSubmission.h), applied by the next encode in the order it
    // was set; a call that reads the applied state applies it first (applyPending)
    FrameSubmission pending;

    // The game's live lists of FIRe players, which the draw replays recorded: main thread only (setFire, setDisplays,
    // snapshotLive)
    std::vector<LyN::FIRe::Player*> mainFire;
    std::vector<Renderer::Display> mainDisplays;
    void snapshotLive(FrameSubmission& submission, u32 width, u32 height);
    void applyPending(u32 width, u32 height);
    static void frameTargetSize(u32 width, u32 height, u32& targetWidth, u32& targetHeight);
    std::atomic<u32> captureWrites{0};  // captures whose PNG is not written yet (finishOffscreenFrames waits for them)
    void applyPending();
#ifdef ZD_VR
    FrameStats encodeEyes(const EyeView (&eyes)[2], f32 scale, const Platform::FrameTarget& hud,
                          const Platform::FrameTarget& handScreen, const EyeDrawn& eyeDrawn);
    void encodeHandScreen(const Display& display, const Platform::FrameTarget& target, FrameStats& stats);
    void encodeToneMap(id<MTLCommandBuffer> commandBuffer, const FrameUniforms& frameUniforms);
    void handTargetsSwap();

    // The targets a view of the hand's screen's size is drawn in, kept beside the eyes' (EyeViews.mm)
    static constexpr int kHandTargets = 40;
    id<MTLTexture> handTargets[kHandTargets];
    u32 handTargetSizes[4] = {};
    void encodePadTab(id<MTLCommandBuffer> commandBuffer, const Platform::FrameTarget& target,
                      const Display::HandScreen& screen, std::span<const FireRecording> word);
    void encodePadScreen(const Display& display, const Platform::FrameTarget& target, FrameStats& stats);
    id<MTLRenderPipelineState> handScreenPass;
    id<MTLRenderPipelineState> mapScreenPass;
    id<MTLRenderPipelineState> padSheetPass;
    id<MTLRenderPipelineState> padTabPass;
    id<MTLRenderPipelineState> scopeScreenPass;
    id<MTLTexture> scopeTarget;  // the scope's view after the post chain, before the display's gamma
    id<MTLTexture> mapTarget;  // the minimap's, for the pad
    id<MTLTexture> padMap;  // and the pad's screen with it
    id<MTLTexture> padMenu;  // or with the backpack
    bool viewWithoutPost = false;  // encodeView ends with the tone mapping, in sceneRT
    bool eyeView = false;  // encodeView draws for an eye
    id<MTLRenderPipelineState> eyeResolvePass;
    id<MTLDepthStencilState> eyeResolveDepth;
    id<MTLTexture> eyeDepth;  // the view's depth at the eye image's size
    void encodeEyeResolve(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output, u32 width, u32 height);
    void encodeHud(const Platform::FrameTarget& target);  // Renderer::drawEyes (EyeViews.mm)
#endif
    void apply(FrameSubmission& submission);
    void applyEventVideoFrames(const std::vector<LyN::Events::EventVideoFrame>& frames);
    void applyRenderParams(const LyN::K3D::RenderParamsManager::View& view, const std::vector<RenderBlock>& blocks);

    FrameStats encode(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output, const Camera& camera,
                      u32 width, u32 height);

    // A view of the level into `output` (0x47FD00 for a display entry): its settings, clip planes,
    // sectors, sun, environment lights, scene and post chain. `display`: a later display entry's (the
    // run-time visuals, the shadow levels and maps, the LOD levels as the main view left them)
    void encodeView(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output, const Camera& camera,
                    u32 width, u32 height, bool display, FrameStats& stats);

    // A display entry with its own view (Renderer::Display::scene): its view with its masks and render
    // parameters at the window's size into displayTarget, then drawn into its rectangle of `output`
    void encodeLaterView(id<MTLCommandBuffer> commandBuffer, const Display& display, const Camera& camera,
                         id<MTLTexture> target, u32 width, u32 height, FrameStats& stats);
    void encodeDisplayView(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output,
                           const Renderer::Display& display, u32 width, u32 height, FrameStats& stats);

    // The camera's clip planes (camera +0x118, +0x11C): the settings' camera block (group 0x10),
    // set every frame in encode. The camera's defaults (0x4A08B0) until the first frame.
    f32 clipNear = kClipNearDefault;
    f32 clipFar = kClipFarDefault;

    // The particles' and mesh particles' K3D_material_Refraction draws of this frame, built with
    // the scene's particles and drawn by the post chain's refraction effect.
    struct SceneRefraction {
        std::vector<DrawItem> meshes;
        std::vector<ParticleDraw> particles;
        id<MTLBuffer> particleVertices = nil;
    };

    FrameUniforms encodeScene(id<MTLCommandBuffer> commandBuffer, const Camera& camera, u32 width, u32 height,
                              const ViewSettings& vs, const std::vector<GpuLight>& frameLightList, bool capture,
                              FrameStats& stats, Gear::Mat4& viewProjection, SceneRefraction* refraction = nullptr);
    void encodePost(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output, const Camera& camera,
                    u32 width, u32 height, const ViewSettings& vs, FrameUniforms& frameUniforms,
                    const Gear::Mat4& viewProjection, const SceneRefraction& refraction, FrameStats& stats);
    bool renderToPng(const Camera& camera, u32 width, u32 height, const std::string& path, u32 frames);
    bool renderSequenceToPngs(const std::vector<Camera>& cameras, u32 width, u32 height,
                              const std::vector<std::string>& paths, const std::function<void(size_t)>& beforeFrame);
    void captureOutput(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* passDescriptor,
                       const std::string& path);
    static bool writePng(const std::string& path, void* pixels, u32 width, u32 height, bool rgba);
    void dumpEnvCaptures(const std::string& prefix);

    // ---- The debug dumps of the shadow maps (Debug.mm) ----

    // ZD_SHADOW_DUMP=prefix[:text] (debug.mm): each spot shadow map as the last frame left it (of
    // the lights whose object's name contains the text), its depths stretched over their range
    void dumpShadowMaps(const std::string& spec);

    // ZD_SHADOW_HASH=file (debug.mm): every frame, after its shadow pass, a hash of each spot shadow map's texels
    // (the maps the lighting pass reads) as the frame's command buffer completes, one line per map in the file:
    // frame, slice, resolution, hash. Two builds that leave the same maps give the same lines
    void hashShadowMaps(id<MTLCommandBuffer> commandBuffer, const char* path);

    // ---- This struct's own layout, as the plain C++ files and the Objective-C++ files see it (ImplLayout.h) ----

    static ImplLayout layoutPlain();
    static ImplLayout layoutObjc();
    static void checkLayout();  // the two agree, or the run stops (Impl's constructor calls it)
};

}  // namespace Host::Render
