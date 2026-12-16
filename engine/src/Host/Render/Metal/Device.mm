// Device (source): the device side of the Metal renderer, and the cache of what the render encoders were last given.
//
// Renderer::Impl's constructor (the ZD_* switches the renderer reads, every pipeline state, depth-stencil state and
// sampler, the 1x1 fallback textures), the shader libraries and the helpers that make a pipeline from two shader
// functions, and the render targets (makeTarget, ensureTargets). Then EncoderState (class in Device.h): the
// encoder's remembered bindings, so that setting the same value again is skipped.
//
// Was: device.mm, encoder_state.mm. Specified by docs/performance_report.md (F4, the state cache) and
// docs/debug_switches.md (the ZD_* switches); the addresses cited are the exe's draw-state tables (0x4ABA00) and passes.

#include "Render/Metal/Device.h"

#include <algorithm>
#include <cstddef>
#include <cstdlib>

#include "Gear/Logging/DebugSwitches.h"
#include "Render/Metal/RendererImpl.h"
#include "Render/ShaderManifest.h"

namespace Host::Render {

namespace {

// The SfxMat-style forward pipelines are made per blend mode: 0 = none, 1..4 = the blend states 0x25..0x28 (0x4ABA00)
constexpr u32 kSfxBlendModeCount = 5;

// The CrackDirt decals (0x4EF9A0): three blend modes (alpha blend, additive, multiply), and a bit set of the G-buffer
// targets a decal writes (decalTargets); 3 bits make 8 combinations
constexpr u32 kDecalBlendModeCount = 3;
constexpr u32 kDecalTargetCombinationCount = 8;
constexpr int kGBufferTargetCount = 4;  // albedo, normal, precomputed lighting, light params
constexpr u32 kDecalTargetAlbedo = 1;
constexpr u32 kDecalTargetNormal = 4;
constexpr u32 kDecalTargetNone = 0;  // the precomputed lighting target is never written by a decal
constexpr u32 kDecalTargetLightParams = 2;

// The post-process mask draws (0x4F3E90): one pipeline per set of colour channels written (bit 0 red, 1 green, 2 blue,
// 3 alpha: 16 states), and a 17th for the +0x17C = 4 layers' own blend (DestColor / InvDestColor, blue only)
constexpr u32 kMaskStateCount = 17;
constexpr u32 kMaskChannelStateCount = 16;
constexpr u32 kMaskStateRed = 1;
constexpr u32 kMaskStateGreen = 2;
constexpr u32 kMaskStateBlue = 4;
constexpr u32 kMaskStateAlpha = 8;

// k3d::Vertex's attributes: position, normal, uv0, uv1, tangent, color
constexpr int kVertexAttributeCount = 6;

// The skinned draws' extra attributes (k3d::BlendVertex, in vertex slot kSkinBlendSlot): weights and indices
constexpr int kSkinWeightsAttribute = 6;
constexpr int kSkinIndicesAttribute = 7;

// vfx::ParticleVertex's attributes: position, uv, normal, life, color
constexpr int kParticleAttributeCount = 5;

// The light shafts' mesh (buildShaftMesh): position, normal (3 floats each), UV0, UV1 (2 floats each), 40 bytes
constexpr int kShaftAttributeCount = 4;
constexpr int kShaftVectorBytes = 12;
constexpr int kShaftUv0Offset = 24;
constexpr int kShaftUvBytes = 8;
constexpr int kShaftVertexStride = 40;

// The G-buffer's stencil states read and write every bit
constexpr u32 kStencilAllBits = 0xFF;

// The 1x1 fallback textures (BGRA8: 4 bytes a pixel): opaque white, and a cube of opaque black
constexpr NSUInteger kBytesPerPixel = 4;
constexpr u32 kOpaqueWhitePixel = 0xFFFFFFFF;
constexpr u32 kOpaqueBlackPixel = 0xFF000000;
constexpr int kCubeFaceCount = 6;

// [I] the tile light-mask buffer starts as a 4-byte private placeholder; Lights.mm regrows it when a frame needs more
constexpr NSUInteger kTileMasksPlaceholderBytes = 4;

// The shafts' targets are a quarter of the view's size on each side
constexpr u32 kShaftTargetDivisor = 4;

// A shader library's file name ends with this (the build's, shaders/MetalShaders.cmake)
constexpr const char* kLibraryExtension = ".metallib";

// ZD_NO_STATE_CACHE=1: every set goes through (to compare a frame with and without the cache)
bool disabled() {
    static const bool off = Gear::switchGet("ZD_NO_STATE_CACHE") != nullptr;
    return off;
}

}  // namespace

// The device side: shader libraries, pipelines, depth states, samplers and render targets.
// A shader function: fn("rabbids/basic", "GM_vs_Main") is GM_vs_Main in rabbids/basic.hlsl.
id<MTLLibrary> Renderer::Impl::shaderLibrary(const char* file) {
    auto found = shaderLibraries.find(file);
    if (found == shaderLibraries.end()) {
        // The shader start-up check, once per process before the first library (wave 8d, Render/ShaderManifest.h): a
        // library the build's manifest lists and the folder lacks is the same failure the load below would be, found at the start
        const ShaderCheck& check = initializeShaders(shaderDir, kLibraryExtension);
        for (const std::string& missing : check.missing)
            if (missing == file) throw Gear::LoadError(Gear::format("shader library %s is missing", file));

        NSError* error = nil;
        NSURL* url = [NSURL fileURLWithPath:@((shaderDir + "/" + file + kLibraryExtension).c_str())];
        id<MTLLibrary> metalLibrary = [device newLibraryWithURL:url error:&error];

        if (!metalLibrary)
            throw Gear::LoadError(Gear::format("shader library %s: %s", file, error.localizedDescription.UTF8String));
        found = shaderLibraries.emplace(file, metalLibrary).first;
    }

    return found->second;
}

id<MTLFunction> Renderer::Impl::fn(const char* file, const char* name) {
    id<MTLFunction> function = [shaderLibrary(file) newFunctionWithName:@(name)];
    if (!function) throw Gear::LoadError(Gear::format("shader library %s has no function %s", file, name));
    return function;
}

id<MTLComputePipelineState> Renderer::Impl::makeCompute(id<MTLFunction> function) {
    NSError* error = nil;
    id<MTLComputePipelineState> pipeline = [device newComputePipelineStateWithFunction:function error:&error];
    if (!pipeline)
        throw Gear::LoadError(
            Gear::format("pipeline %s: %s", function.name.UTF8String, error.localizedDescription.UTF8String));

    return pipeline;
}

id<MTLRenderPipelineState> Renderer::Impl::makePipeline(id<MTLFunction> vertexFunction,
                                                        id<MTLFunction> fragmentFunction,
                                                        std::initializer_list<MTLPixelFormat> colorFormats,
                                                        MTLPixelFormat depthFormat, MTLVertexDescriptor* vertexLayout,
                                                        bool blendEnabled, MTLPixelFormat stencilFormat,
                                                        bool depthPassTwin) {
    MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
    descriptor.vertexFunction = vertexFunction;
    descriptor.fragmentFunction = fragmentFunction;
    descriptor.vertexDescriptor = vertexLayout;
    int colorIndex = 0;
    for (MTLPixelFormat colorFormat : colorFormats) descriptor.colorAttachments[colorIndex++].pixelFormat = colorFormat;
    descriptor.depthAttachmentPixelFormat = depthFormat;
    descriptor.stencilAttachmentPixelFormat = stencilFormat;
    if (blendEnabled) {
        auto* attachment = descriptor.colorAttachments[0];
        attachment.blendingEnabled = YES;
        attachment.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        attachment.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        attachment.sourceAlphaBlendFactor = MTLBlendFactorOne;
        attachment.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    }

    NSError* error = nil;
    id<MTLRenderPipelineState> pipeline = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if (!pipeline)
        throw Gear::LoadError(Gear::format("pipeline %s/%s: %s", vertexFunction.name.UTF8String,
                                           fragmentFunction ? fragmentFunction.name.UTF8String : "-",
                                           error.localizedDescription.UTF8String));

    // The G-buffer draw's twin for the "Z Color buffer" pass (0x4CA3C0): the same functions with no colour written
    // (the pass's global blend state 0x14, 0x4CA4B0: write mask 0), so the pass's depth comes out of the very same
    // vertex stage and, for an alpha-tested draw, the same discards
    if (depthPassTwin) {
        for (int i = 0; i < colorIndex; i++) descriptor.colorAttachments[i].writeMask = MTLColorWriteMaskNone;

        id<MTLRenderPipelineState> twin = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!twin)
            throw Gear::LoadError(Gear::format("depth pass pipeline %s/%s: %s", vertexFunction.name.UTF8String,
                                               fragmentFunction ? fragmentFunction.name.UTF8String : "-",
                                               error.localizedDescription.UTF8String));

        depthPassPipelines[(__bridge const void*)pipeline] = twin;
    }

    return pipeline;
}

// CrackDirt blend states (0x4EF9A0): alpha blend, additive, or multiply; each target
// written (RGB only) only when the decal has the matching texture. The exe's mask enables the normal target (its RT0)
// with a bump map, the light properties (RT1) with a specular map, the albedo (RT2) always and the precomputed
// lighting (RT3) with a diffuse; the pixel shaders write RT2 only in the diffuse variants and never RT3, so what is
// written is the albedo with a diffuse and nothing for the precomputed lighting (known-bugs.md #268, OT-0133).
// vs: rabbids/basic.hlsl's GM_vs_Main, or GM_vs_Main_Skinning for a run-time object's skinned decal
id<MTLRenderPipelineState> Renderer::Impl::makeDecalPipeline(id<MTLFunction> vertexFunction,
                                                             MTLVertexDescriptor* vertexLayout, u32 blendMode,
                                                             u32 targets) {
    MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
    descriptor.vertexFunction = vertexFunction;
    descriptor.fragmentFunction = fn("material/crackDirt", "ps_CrackDirt_GBufferMonoPass");
    descriptor.vertexDescriptor = vertexLayout;
    const MTLPixelFormat formats[kGBufferTargetCount] = {kAlbedoFormat, kNormalFormat, kPrecompFormat,
                                                         kLightParamsFormat};

    // albedo, normal, precomputed lighting, light params
    const u32 targetBit[kGBufferTargetCount] = {kDecalTargetAlbedo, kDecalTargetNormal, kDecalTargetNone,
                                                kDecalTargetLightParams};

    for (int i = 0; i < kGBufferTargetCount; i++) {
        auto* attachment = descriptor.colorAttachments[i];
        attachment.pixelFormat = formats[i];
        bool written = targetBit[i] && (targets & targetBit[i]);
        attachment.writeMask =
            written ? (MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue) : MTLColorWriteMaskNone;
        if (!written) continue;
        attachment.blendingEnabled = YES;
        switch (blendMode) {
            case 0:
                attachment.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
                attachment.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
                break;
            case 1:
                attachment.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
                attachment.destinationRGBBlendFactor = MTLBlendFactorOne;
                break;
            default:
                attachment.sourceRGBBlendFactor = MTLBlendFactorZero;
                attachment.destinationRGBBlendFactor = MTLBlendFactorSourceColor;
                break;
        }
    }

    descriptor.depthAttachmentPixelFormat = kDepthFormatMtl();
    descriptor.stencilAttachmentPixelFormat = kStencilFormat;  // drawn in the G-buffer pass
    NSError* error = nil;
    id<MTLRenderPipelineState> pipeline = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if (!pipeline) throw Gear::LoadError(Gear::format("decal pipeline: %s", error.localizedDescription.UTF8String));

    return pipeline;
}

// SplashRabbids blend states 0x25..0x28 (0x4ABA00): colour by blend mode, alpha Zero /
// InvSrcAlpha; mode 0 = blend state 0 (no blending).
id<MTLRenderPipelineState> Renderer::Impl::makeSfxPipeline(id<MTLFunction> vertexFunction,
                                                           id<MTLFunction> fragmentFunction, MTLPixelFormat colorFormat,
                                                           u32 blendMode, MTLVertexDescriptor* vertexLayout) {
    MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
    descriptor.vertexFunction = vertexFunction;
    descriptor.fragmentFunction = fragmentFunction;
    descriptor.vertexDescriptor = vertexLayout;
    descriptor.depthAttachmentPixelFormat = kDepthFormatMtl();
    auto* attachment = descriptor.colorAttachments[0];
    attachment.pixelFormat = colorFormat;
    if (blendMode != 0) {
        // By blend mode: the colour's source and destination factors
        static const MTLBlendFactor sourceFactors[kSfxBlendModeCount] = {MTLBlendFactorOne, MTLBlendFactorSourceAlpha,
                                                                         MTLBlendFactorOne, MTLBlendFactorSourceAlpha,
                                                                         MTLBlendFactorOne};

        static const MTLBlendFactor destinationFactors[kSfxBlendModeCount] = {
            MTLBlendFactorZero, MTLBlendFactorOneMinusSourceAlpha, MTLBlendFactorOneMinusSourceAlpha, MTLBlendFactorOne,
            MTLBlendFactorOne};

        attachment.blendingEnabled = YES;
        attachment.sourceRGBBlendFactor = sourceFactors[blendMode];
        attachment.destinationRGBBlendFactor = destinationFactors[blendMode];
        attachment.sourceAlphaBlendFactor = MTLBlendFactorZero;
        attachment.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    }

    NSError* error = nil;
    id<MTLRenderPipelineState> pipeline = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
    if (!pipeline)
        throw Gear::LoadError(Gear::format("pipeline %s/%s: %s", vertexFunction.name.UTF8String,
                                           fragmentFunction.name.UTF8String, error.localizedDescription.UTF8String));

    return pipeline;
}

// The renderer's constructor: one long sequence of independent set-ups, kept whole. Renderer::Impl is a private nested
// type, so a step outside the constructor would have to be a new member declared in RendererImpl.h (not editable here),
// and the steps share the vertex descriptors, the shader functions and the G-buffer formats made along the way. Its
// steps, in order:
// the profiler and queue; the ZD_* switches; the vertex descriptor and the G-buffer, forward, sky, lighting, ambient
// occlusion, environment, post-process and fog pipelines; the lens flares; SfxMat and the particles; refraction, LDR
// bloom, shadows; the skinned variants; the light shafts; the CrackDirt decals; the depth-stencil states; the
// samplers; the 1x1 fallback textures and the empty light buffer.
Renderer::Impl::Impl(id<MTLDevice> dev, const std::string& shaderDir) : device(dev), shaderDir(shaderDir) {
    checkLayout();  // the plain C++ files read this struct too (Render/MetalForPlainCpp.h)

    debug.profile = Gear::switchGet("ZD_PROFILE") != nullptr;
    if (debug.profile) {
        profilerStore = GpuProfiler::create(device);
        profiler = profilerStore.get();
        debug.profile = profiler != nullptr;
    }

    queue = [device newCommandQueue];

    // The switches read every frame (DebugSettings), first from the environment
    if (const char* value = Gear::switchGet("ZD_DEBUG_VIEW")) debug.debugView = u32(std::atoi(value));
    if (const char* value = Gear::switchGet("ZD_SECTION_Z")) debug.sectionCut = f32(std::atof(value));
    debug.toneMap = Gear::switchGet("ZD_TONEMAP") != nullptr;
    debug.noBloom = Gear::switchGet("ZD_NO_BLOOM") != nullptr;
    debug.lightCulling = Gear::switchGet("ZD_NO_LIGHT_CULL") == nullptr;
    debug.frustumCulling = Gear::switchGet("ZD_NO_FRUSTUM_CULL") == nullptr;
    debug.sectors = Gear::switchGet("ZD_NO_SECTORS") == nullptr;
    debug.occluders = Gear::switchGet("ZD_NO_OCCLUDERS") == nullptr;
    debug.viewDistances = Gear::switchGet("ZD_NO_VIEW_DISTANCE") == nullptr;
    debug.logSectors = Gear::switchGet("ZD_LOG_SECTORS") != nullptr;
    debug.logFlareVolumes = Gear::switchGet("ZD_LOG_FLARE_VOLUMES") != nullptr;
    if (const char* value = Gear::switchGet("ZD_LOG_ITEMS")) debug.logItems = *value ? value : "1";
    if (const char* value = Gear::switchGet("ZD_SMOG_SCALE")) debug.smogScale = f32(std::atof(value));
    debug.noSfx = Gear::switchGet("ZD_NO_SFX") != nullptr;
    debug.noParticles = Gear::switchGet("ZD_NO_PARTICLES") != nullptr;
    debug.noRefraction = Gear::switchGet("ZD_NO_REFRACTION") != nullptr;
    debug.noRemanence = Gear::switchGet("ZD_NO_REMANENCE") != nullptr;
    debug.noVignetteBlend = Gear::switchGet("ZD_NO_VIGNETTE_BLEND") != nullptr;
    if (const char* value = Gear::switchGet("ZD_SHOW_COLLISION")) debug.collision = u32(std::max(0, std::atoi(value)));
    if (const char* value = Gear::switchGet("ZD_SHOW_NAVMESH")) {
        debug.navMesh = true;
        debug.navLayer = u32(std::max(0, std::atoi(value)));
    }

    if (const char* value = Gear::switchGet("ZD_NAVMESH_DEPTH")) debug.navDepthTest = std::atoi(value) != 0;

    // Read at the level's load
    srgbAllGammaTextures = Gear::switchGet("ZD_SRGB_COLOR_MAPS") != nullptr;
    firstLayerOnly = Gear::switchGet("ZD_FIRST_LAYER") != nullptr;
    envCapture = Gear::switchGet("ZD_NO_ENV_CAPTURE") == nullptr;

    // the retired deviation #1: the Wii U look, off by default
    if (Gear::switchGet("ZD_RESTORE_VIGNETTE")) options.restoreVignette = true;
    if (Gear::switchGet("ZD_PC_NORMALS")) options.normalMaps = false;
    if (const char* value = Gear::switchGet("ZD_RESTORE_LENS_DIRT")) options.restoreLensDirt = std::atoi(value) != 0;
    if (const char* value = Gear::switchGet("ZD_LENS_DIRT_STRENGTH")) options.lensDirtStrength = f32(std::atof(value));

    // The scene's vertex layout: k3d::Vertex in buffer 0
    MTLVertexDescriptor* vertexDescriptor = [MTLVertexDescriptor vertexDescriptor];
    const NSUInteger offsets[kVertexAttributeCount] = {
        offsetof(LyN::K3D::Vertex, position), offsetof(LyN::K3D::Vertex, normal),  offsetof(LyN::K3D::Vertex, uv0),
        offsetof(LyN::K3D::Vertex, uv1),      offsetof(LyN::K3D::Vertex, tangent), offsetof(LyN::K3D::Vertex, color)};
    const MTLVertexFormat formats[kVertexAttributeCount] = {MTLVertexFormatFloat3, MTLVertexFormatFloat3,
                                                            MTLVertexFormatFloat2, MTLVertexFormatFloat2,
                                                            MTLVertexFormatFloat4, MTLVertexFormatFloat4};

    for (int i = 0; i < kVertexAttributeCount; i++) {
        vertexDescriptor.attributes[i].format = formats[i];
        vertexDescriptor.attributes[i].offset = offsets[i];
        vertexDescriptor.attributes[i].bufferIndex = 0;
    }

    vertexDescriptor.layouts[0].stride = sizeof(LyN::K3D::Vertex);
    gbufferVertexDescriptor = vertexDescriptor;

    // The G-buffer, forward, sky, self-illumination and trail pipelines
    auto gbufferFormats = {kAlbedoFormat, kNormalFormat, kPrecompFormat, kLightParamsFormat};
    const MTLPixelFormat noDepth = MTLPixelFormatInvalid;
    id<MTLFunction> quad = fn("core/utils", "vs_Copy");  // the full-screen passes' vertex stage
    id<MTLFunction> basicGM = fn("rabbids/basic", "GM_vs_Main");

    gbufferOpaque = makePipeline(basicGM, fn("rabbids/basic", "GM_ps_Main"), gbufferFormats, kDepthFormatMtl(),
                                 vertexDescriptor, false, kStencilFormat, true);
    gbufferMask = makePipeline(basicGM, fn("rabbids/basic", "GM_ps_Main_AlphaTest"), gbufferFormats, kDepthFormatMtl(),
                               vertexDescriptor, false, kStencilFormat, true);
    gbufferMaskDxt1 = makePipeline(basicGM, fn("rabbids/basic", "GM_ps_Main_AlphaTestDxt1"), gbufferFormats,
                                   kDepthFormatMtl(), vertexDescriptor, false, kStencilFormat, true);
    basicOpaquePass = makePipeline(fn("material/basicOpaque", "GM_vs_Main"), fn("material/basicOpaque", "GM_ps_Main"),
                                   gbufferFormats, kDepthFormatMtl(), vertexDescriptor, false, kStencilFormat, true);
    for (u32 blend = 1; blend < kSfxBlendModeCount; blend++)
        forwardBasic[blend] = makeSfxPipeline(fn("rabbids/basic", "FW_vs_Main"), fn("rabbids/basic", "FW_ps_Main"),
                                              kHdrFormat, blend, vertexDescriptor);
    vertexTransparencyPass = makeSfxPipeline(fn("material/vertexTransparency", "vs_Transparency_Vertex"),
                                             fn("material/vertexTransparency", "ps_Transparency_Vertex_Scene"),
                                             kHdrFormat, 1, vertexDescriptor);
    vertexNoLightingPass = makeSfxPipeline(fn("material/vertexTransparency", "vs_Transparency_NoLighting_Scene"),
                                           fn("material/vertexTransparency", "ps_Transparency_Vertex_Scene"),
                                           kHdrFormat, 1, vertexDescriptor);
    selfIllumPass =
        makeSfxPipeline(fn("material/selfIllumOpaque", "VS_RenderSelfIllum"),
                        fn("material/selfIllumOpaque", "PS_RenderSelfIllum"), kHdrFormat, 0, vertexDescriptor);
    trailPass = makePipeline(fn("material/vertexTransparency", "vs_Transparency_NoLighting"),
                             fn("material/vertexTransparency", "ps_Transparency_Vertex"), {kHdrFormat},
                             kDepthFormatMtl(), nil, true);
    skyPass = makePipeline(fn("material/skyMat", "vs_SkyMatMain"), fn("material/skyMat", "ps_SkyMatMain"), {kHdrFormat},
                           kDepthFormatMtl(), vertexDescriptor);

    // The deferred lighting and the ambient occlusion passes
    lighting = makePipeline(quad, fn("lighting/deferredLight", "ps_Main_Lighting2D"), {kHdrFormat}, noDepth, nil);
    aoPositionPass = makePipeline(quad, fn("lighting/ambientOcclusion", "ps_Main_ComputePosFromZ"),
                                  {MTLPixelFormatRGBA16Float}, noDepth, nil);

    // 0x51A6B0 selects tech_AmbientOcclusion16 (+0x2fe0), not its 32-tap variant.
    aoComputePass = makePipeline(quad, fn("lighting/ambientOcclusion", "ps_Main_AmbientOcclusion16"),
                                 {MTLPixelFormatR8Unorm}, noDepth, nil);
    aoBlurPass = makePipeline(quad, fn("lighting/ambientOcclusion", "ps_Main_AmbientOcclBlur"), {MTLPixelFormatR8Unorm},
                              noDepth, nil);
    aoEdgePass = makePipeline(quad, fn("lighting/ambientOcclusion", "ps_Main_AmbientOcclEdge"), {MTLPixelFormatR8Unorm},
                              noDepth, nil);
    aoResolvePass = makePipeline(quad, fn("lighting/ambientOcclusion", "zd_ps_Main_AmbientResolve"),
                                 {MTLPixelFormatR8Unorm}, noDepth, nil);
    {
        // The second 16-tap draw (0x51A6B0, offsets 16..31) adds to the first: blend state 5
        MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
        descriptor.vertexFunction = quad;
        descriptor.fragmentFunction = fn("lighting/ambientOcclusion", "ps_Main_AmbientOcclusion16");
        auto* attachment = descriptor.colorAttachments[0];
        attachment.pixelFormat = MTLPixelFormatR8Unorm;
        attachment.blendingEnabled = YES;
        attachment.destinationRGBBlendFactor = MTLBlendFactorOne;
        attachment.sourceRGBBlendFactor = MTLBlendFactorOne;
        attachment.destinationAlphaBlendFactor = MTLBlendFactorOne;
        attachment.sourceAlphaBlendFactor = MTLBlendFactorOne;
        NSError* error = nil;
        aoComputeAddPass = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!aoComputeAddPass) LOG_ERROR("ambient AO pipeline: %s", error.localizedDescription.UTF8String);
    }

    // The environment light, the tile light culling, the scene, downscale, bloom, zoom blur and depth-of-field passes
    envPackPass = makePipeline(quad, fn("zd/lighting/environmentLight", "fs_env_pack"), {MTLPixelFormatRGB10A2Unorm},
                               noDepth, nil);
    envFilterPass = makePipeline(quad, fn("lighting/environmentLight", "EnvFilterMainPS"), {MTLPixelFormatRGB10A2Unorm},
                                 noDepth, nil);
    envCopyPass =
        makePipeline(quad, fn("lighting/environmentLight", "EnvCopyMainPS"), {MTLPixelFormatRGBA8Unorm}, noDepth, nil);
    lightCullPass = makeCompute(fn("zd/lighting/lightCulling", "cs_cull_lights"));
    tileMasks = [device newBufferWithLength:kTileMasksPlaceholderBytes options:MTLResourceStorageModePrivate];
    scenePass = makePipeline(quad, fn("postprocess/hdr_Rendering", "ps_FinalRendering"), {kHdrFormat}, noDepth, nil);
    downscale =
        makePipeline(quad, fn("postprocess/postprocess_downscale", "PS_Downscale2x2"), {kPackedFormat}, noDepth, nil);
    bloomBrightpass =
        makePipeline(quad, fn("postprocess/postprocess_bloom", "PS_BloomBrightpass"), {kLdrFormat}, noDepth, nil);
    bloomBlur = makePipeline(quad, fn("postprocess/postprocess_utils", "PS_LogBlur"), {kLdrFormat}, noDepth, nil);
    zoomBlurPass =
        makePipeline(quad, fn("postprocess/postprocess_main", "PS_ComputeZoomBlur"), {kLdrFormat}, noDepth, nil);

    dofFirst = makePipeline(quad, fn("postprocess/postprocess_main", "PS_DOF_FirstPass"), {kLdrFormat}, noDepth, nil);
    {
        // PS_RemanenceCopy into the accumulation buffer (0x5202E0): opaque the frame the buffer is made (blend state 0),
        // else blend state 0x18 (0x4ABA00: BlendFactor / InvBlendFactor, every channel; the factor is set per draw)
        remanenceFirst =
            makePipeline(quad, fn("postprocess/postprocess_main", "PS_RemanenceCopy"), {kLdrFormat}, noDepth, nil);
        MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
        descriptor.vertexFunction = quad;
        descriptor.fragmentFunction = fn("postprocess/postprocess_main", "PS_RemanenceCopy");
        auto* attachment = descriptor.colorAttachments[0];
        attachment.pixelFormat = kLdrFormat;
        attachment.blendingEnabled = YES;
        attachment.sourceAlphaBlendFactor = MTLBlendFactorBlendColor;
        attachment.sourceRGBBlendFactor = MTLBlendFactorBlendColor;
        attachment.destinationAlphaBlendFactor = MTLBlendFactorOneMinusBlendColor;
        attachment.destinationRGBBlendFactor = MTLBlendFactorOneMinusBlendColor;
        NSError* error = nil;
        remanenceBlend = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!remanenceBlend)
            throw Gear::LoadError(std::string("remanence pipeline: ") + error.localizedDescription.UTF8String);
    }

    // The edge smoothing, and the fog and smog passes
    aaPass = makePipeline(quad, fn("postprocess/postprocess_main", "PS_EdgeSmooth"), {kHdrFormat}, noDepth, nil);
    {
        // Fog blend: src * (1 - a) + dst * a (InvSrcAlpha / SrcAlpha), RGB only
        MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
        descriptor.vertexFunction = quad;
        descriptor.fragmentFunction = fn("core/fog", "ps_Fog_Smog");
        auto* attachment = descriptor.colorAttachments[0];
        attachment.pixelFormat = kHdrFormat;
        attachment.blendingEnabled = YES;
        attachment.sourceRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        attachment.destinationRGBBlendFactor = MTLBlendFactorSourceAlpha;
        attachment.writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
        descriptor.stencilAttachmentPixelFormat = kStencilFormat;  // the fog quad tests the G-buffer's mark
        NSError* error = nil;
        fogPass = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (fogPass) {  // Smog Final: the same blend (state 42), without the stencil
            descriptor.stencilAttachmentPixelFormat = MTLPixelFormatInvalid;
            descriptor.fragmentFunction = fn("rabbids/smog", "ps_2D");
            smogFinalPass = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        }

        if (fogPass && smogFinalPass) {  // Smog Objects (0x4FCCC0's blend state): max, max, max, add
            MTLRenderPipelineDescriptor* smogDescriptor = [MTLRenderPipelineDescriptor new];
            smogDescriptor.vertexFunction = fn("rabbids/smog", "vs_3D");
            smogDescriptor.fragmentFunction = fn("rabbids/smog", "ps_3D");
            smogDescriptor.vertexDescriptor = vertexDescriptor;
            auto* smogAttachment = smogDescriptor.colorAttachments[0];
            smogAttachment.pixelFormat = MTLPixelFormatRGBA16Float;  // A16B16G16R16F
            smogAttachment.blendingEnabled = YES;
            smogAttachment.rgbBlendOperation = MTLBlendOperationMax;
            smogAttachment.alphaBlendOperation = MTLBlendOperationAdd;
            smogAttachment.destinationRGBBlendFactor = MTLBlendFactorOne;
            smogAttachment.sourceRGBBlendFactor = MTLBlendFactorOne;
            smogAttachment.destinationAlphaBlendFactor = MTLBlendFactorOne;
            smogAttachment.sourceAlphaBlendFactor = MTLBlendFactorOne;
            smogObjectsPass = [device newRenderPipelineStateWithDescriptor:smogDescriptor error:&error];
        }

        if (!fogPass) throw Gear::LoadError(std::string("fog pipeline: ") + error.localizedDescription.UTF8String);
    }

    // The final post-process passes and the display passes
    postPassHdr = makePipeline(quad, fn("postprocess/postprocess_main", "PS_Main"), {kHdrFormat}, noDepth, nil);
    chromaticPass = makePipeline(quad, fn("postprocess/postprocess_main", "PS_Main_ChromaticAberration"),
                                 {metalPixelFormat(kColorFormat)}, noDepth, nil);
    dofBorder = makePipeline(quad, fn("postprocess/postprocess_main", "PS_DOF_BorderPass"), {kLdrFormat}, noDepth, nil);
    dofBlur = makePipeline(quad, fn("postprocess/postprocess_main", "PS_DOF_BlurPass"), {kLdrFormat}, noDepth, nil);
    postPass = makePipeline(quad, fn("postprocess/postprocess_main", "PS_Main"), {metalPixelFormat(kColorFormat)},
                            noDepth, nil);
    gammaPass =
        makePipeline(quad, fn("zd/core/gamma", "ps_DisplayGamma"), {metalPixelFormat(kColorFormat)}, noDepth, nil);
    viewportPass =
        makePipeline(quad, fn("zd/core/gamma", "ps_DisplayViewport"), {metalPixelFormat(kColorFormat)}, noDepth, nil);
    gammaViewportPass = makePipeline(quad, fn("zd/core/gamma", "ps_DisplayGammaViewport"),
                                     {metalPixelFormat(kColorFormat)}, noDepth, nil);

    {
        // Blend state 14 (0x4ABA00): SrcAlpha / One, into the A8R8G8B8 lens flare buffer (lensRT).
        // A fixed-point target takes the pixel shader's colour and alpha clamped to 0..1 before
        // the blend and saturates the sum, in Direct3D 9 as in Metal: an element's colour above 1
        // (intensity * 0.25 up to 4) and alpha above 1 (up to 4) count as 1.
        MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
        descriptor.vertexFunction = fn("lighting/lensFlare", "VS_Main");
        descriptor.fragmentFunction = fn("lighting/lensFlare", "PS_LensFlare_Render");
        auto* attachment = descriptor.colorAttachments[0];
        attachment.pixelFormat = kLdrFormat;
        attachment.blendingEnabled = YES;
        attachment.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        attachment.destinationRGBBlendFactor = MTLBlendFactorOne;
        attachment.sourceAlphaBlendFactor = MTLBlendFactorOne;
        attachment.destinationAlphaBlendFactor = MTLBlendFactorOne;
        NSError* error = nil;
        flarePass = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!flarePass) throw Gear::LoadError(std::string("flare pipeline: ") + error.localizedDescription.UTF8String);
        MTLRenderPipelineDescriptor* queryDescriptor = [MTLRenderPipelineDescriptor new];
        queryDescriptor.vertexFunction = fn("lighting/lensFlare", "VS_3D");
        queryDescriptor.fragmentFunction = fn("lighting/lensFlare", "PS_LensFlare_OcclQuery");
        queryDescriptor.depthAttachmentPixelFormat = kDepthFormatMtl();
        flareQueryPass = [device newRenderPipelineStateWithDescriptor:queryDescriptor error:&error];
        if (!flareQueryPass)
            throw Gear::LoadError(std::string("flare query pipeline: ") + error.localizedDescription.UTF8String);
        flareVisibilityPass = makeCompute(fn("zd/lighting/lensFlare", "cs_flare_visibility"));
        dirtRestorePass = makeCompute(fn("zd/lighting/lensFlare", "cs_restore_lens_dirt"));
    }

    // SfxMat: the forward layers by blend mode, the refraction-only and back-buffer copy layers, the G-buffer layer
    id<MTLFunction> sfxForwardPs = fn("rabbids/SfxMat", "FW_ps_Main");
    id<MTLFunction> sfxOnlyRefractPs = fn("rabbids/SfxMat", "FW_ps_OnlyRefract");
    id<MTLFunction> sfxCopyPs = fn("rabbids/SfxMat", "BackBufferCopy_ps_Main");
    id<MTLFunction> sfxGBufferPs = fn("rabbids/SfxMat", "GM_ps_Main");
    id<MTLFunction> sfxVs = fn("rabbids/SfxMat", "FW_vs_Main");

    for (u32 blend = 0; blend < kSfxBlendModeCount; blend++)
        sfxForward[blend] = makeSfxPipeline(sfxVs, sfxForwardPs, kHdrFormat, blend, vertexDescriptor);
    sfxOnlyRefract = makeSfxPipeline(sfxVs, sfxOnlyRefractPs, kHdrFormat, 0, vertexDescriptor);
    sfxCopy = makeSfxPipeline(sfxVs, sfxCopyPs, kHdrFormat, 0, vertexDescriptor);
    sfxGBuffer = makePipeline(sfxVs, sfxGBufferPs, gbufferFormats, kDepthFormatMtl(), vertexDescriptor, false,
                              kStencilFormat, true);
    {
        // vfx::ParticleVertex
        MTLVertexDescriptor* particleVertexDescriptor = [MTLVertexDescriptor vertexDescriptor];
        const NSUInteger particleOffsets[kParticleAttributeCount] = {
            offsetof(LyN::Particles::ParticleVertex, position), offsetof(LyN::Particles::ParticleVertex, uv),
            offsetof(LyN::Particles::ParticleVertex, normal), offsetof(LyN::Particles::ParticleVertex, life),
            offsetof(LyN::Particles::ParticleVertex, color)};
        const MTLVertexFormat particleFormats[kParticleAttributeCount] = {MTLVertexFormatFloat3, MTLVertexFormatFloat2,
                                                                          MTLVertexFormatFloat3, MTLVertexFormatFloat,
                                                                          MTLVertexFormatUChar4Normalized};

        for (int i = 0; i < kParticleAttributeCount; i++) {
            particleVertexDescriptor.attributes[i].format = particleFormats[i];
            particleVertexDescriptor.attributes[i].offset = particleOffsets[i];
            particleVertexDescriptor.attributes[i].bufferIndex = 0;
        }

        particleVertexDescriptor.layouts[0].stride = sizeof(LyN::Particles::ParticleVertex);
        id<MTLFunction> psfxVs = fn("rabbids/SfxMat", "FW_vs_Main_Particle");
        for (u32 blend = 0; blend < kSfxBlendModeCount; blend++)
            psfxForward[blend] = makeSfxPipeline(psfxVs, sfxForwardPs, kHdrFormat, blend, particleVertexDescriptor);

        // The GPU sprite packs (material/GPUSprite.fx tech_Forward): the same four blend states,
        // the sprites pulled from their records (Particles.mm)
        id<MTLFunction> gpuSpriteVs = fn("material/GPUSprite", "FW_vs_Main");
        id<MTLFunction> gpuSpritePs = fn("material/GPUSprite", "FW_ps_Main");
        for (u32 blend = 0; blend < kSfxBlendModeCount; blend++)
            gpuSpritePass[blend] = makeSfxPipeline(gpuSpriteVs, gpuSpritePs, kHdrFormat, blend, nil);
        psfxOnlyRefract = makeSfxPipeline(psfxVs, sfxOnlyRefractPs, kHdrFormat, 0, particleVertexDescriptor);
        psfxCopy = makeSfxPipeline(psfxVs, sfxCopyPs, kHdrFormat, 0, particleVertexDescriptor);
        psfxGBuffer = makePipeline(psfxVs, sfxGBufferPs, gbufferFormats, kDepthFormatMtl(), particleVertexDescriptor,
                                   false, kStencilFormat, true);
        refractionParticlePass = makePipeline(fn("postprocess/refraction_3DPass", "vs_Refraction_Particle"),
                                              fn("postprocess/refraction_3DPass", "ps_Refraction"), {kLdrFormat},
                                              kDepthFormatMtl(), particleVertexDescriptor);
    }

    // Blend state 0: opaque, every channel written (the list's begin 0x4C9B60)
    refractionPass = makePipeline(fn("postprocess/refraction_3DPass", "vs_Refraction"),
                                  fn("postprocess/refraction_3DPass", "ps_Refraction"), {kLdrFormat}, kDepthFormatMtl(),
                                  vertexDescriptor);

    // The LDR bloom batch buffer (AmbientOcclusionBloom.mm): the K3D_material_LDRBloom layers added into it, then it
    // is added to the bloom's brightpass result
    ldrBloomDraw = makePipeline(fn("postprocess/LDRBloom_3DPass", "vs_RenderBloom3D"),
                                fn("postprocess/LDRBloom_3DPass", "ps_RenderBloom3D"), {kLdrFormat}, kDepthFormatMtl(),
                                vertexDescriptor);
    ldrBloomComposite =
        makePipeline(quad, fn("postprocess/LDRBloom_3DPass", "ps_LdrBloomComposite"), {kLdrFormat}, noDepth, nil);
    shadow = makePipeline(fn("lighting/shadowMap", "vs_Main_ShadowMapDB"), nil, {}, kShadowFormat, vertexDescriptor);
    shadowMask =
        makePipeline(fn("lighting/shadowMap", "vs_Main_ShadowMapDB_Mask"),
                     fn("lighting/shadowMap", "ps_Main_ShadowMapDB_Mask"), {}, kShadowFormat, vertexDescriptor);

    // The sun's cascades' viewport clear and its screen shadow mask (sun.mm)
    sunClearPass = makePipeline(fn("lighting/shadowMap", "zd_vs_ClearDepth"), nil, {}, kShadowFormat, nil);
    sunMaskPass = makePipeline(quad, fn("lighting/shadowFiltering", "ps_Main_SunShadow_FilteringMediumDB"),
                               {MTLPixelFormatR8Unorm}, noDepth, nil);
    sunLRShadowPass = makePipeline(quad, fn("lighting/shadowFiltering", "ps_Main_SunLR_Shadow"),
                                   {MTLPixelFormatR8Unorm}, noDepth, nil);
    sunLREdgePass =
        makePipeline(quad, fn("lighting/shadowFiltering", "ps_Main_SunLR_Edge"), {MTLPixelFormatR8Unorm}, noDepth, nil);
    sunLRCopyPass =
        makePipeline(quad, fn("lighting/shadowFiltering", "ps_Main_SunLR_Copy"), {MTLPixelFormatR8Unorm}, noDepth, nil);
    sunLRRefinePass = makePipeline(quad, fn("lighting/shadowFiltering", "ps_Main_SunLR_Refine"),
                                   {MTLPixelFormatR8Unorm}, noDepth, nil);
    shadowSfxPass = makePipeline(fn("rabbids/SfxMat", "ZOnly_vs_Main"), fn("rabbids/SfxMat", "ZOnly_ps_Main"), {},
                                 kShadowFormat, vertexDescriptor);

    {
        // The skinned draws (visual_items.mm, include/OpGeom.hlsli): k3d::Vertex, then the blend
        // stream (k3d::BlendVertex) in buffer 5, the palette in buffer 6
        MTLVertexDescriptor* skinnedDescriptor = [vertexDescriptor copy];
        skinnedDescriptor.attributes[kSkinWeightsAttribute].format = MTLVertexFormatFloat4;
        skinnedDescriptor.attributes[kSkinWeightsAttribute].offset = offsetof(LyN::K3D::BlendVertex, weights);
        skinnedDescriptor.attributes[kSkinWeightsAttribute].bufferIndex = kSkinBlendSlot;
        skinnedDescriptor.attributes[kSkinIndicesAttribute].format = MTLVertexFormatUChar4;
        skinnedDescriptor.attributes[kSkinIndicesAttribute].offset = offsetof(LyN::K3D::BlendVertex, indices);
        skinnedDescriptor.attributes[kSkinIndicesAttribute].bufferIndex = kSkinBlendSlot;
        skinnedDescriptor.layouts[kSkinBlendSlot].stride = sizeof(LyN::K3D::BlendVertex);
        skinnedVertexDescriptor = skinnedDescriptor;
        id<MTLFunction> skinnedGM = fn("rabbids/basic", "GM_vs_Main_Skinning");
        gbufferOpaqueSkinned = makePipeline(skinnedGM, fn("rabbids/basic", "GM_ps_Main"), gbufferFormats,
                                            kDepthFormatMtl(), skinnedDescriptor, false, kStencilFormat, true);
        gbufferMaskSkinned = makePipeline(skinnedGM, fn("rabbids/basic", "GM_ps_Main_AlphaTest"), gbufferFormats,
                                          kDepthFormatMtl(), skinnedDescriptor, false, kStencilFormat, true);
        gbufferMaskDxt1Skinned =
            makePipeline(skinnedGM, fn("rabbids/basic", "GM_ps_Main_AlphaTestDxt1"), gbufferFormats, kDepthFormatMtl(),
                         skinnedDescriptor, false, kStencilFormat, true);
        shadowSkinned = makePipeline(fn("lighting/shadowMap", "vs_Main_ShadowMapDB_Skinning"), nil, {}, kShadowFormat,
                                     skinnedDescriptor);
        shadowMaskSkinned =
            makePipeline(fn("lighting/shadowMap", "vs_Main_ShadowMapDB_Mask_Skinning"),
                         fn("lighting/shadowMap", "ps_Main_ShadowMapDB_Mask"), {}, kShadowFormat, skinnedDescriptor);

        // The post-process mask's draws (PostProcessing.mm, 0x4F3E90): one blend state per set of channels written, its
        // colour-write mask; the 17th is the +0x17C = 4 layers' own (0x4F3E90's last: DestColor / InvDestColor, B only)
        for (int skinned = 0; skinned < 2; skinned++) {
            id<MTLFunction> maskVs =
                fn("postprocess/LDRBloom_3DPass", skinned ? "vs_RenderMask_Skinning" : "vs_RenderMask");
            for (u32 state = 0; state < kMaskStateCount; state++) {
                MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
                descriptor.vertexFunction = maskVs;
                descriptor.fragmentFunction = fn("postprocess/LDRBloom_3DPass", "ps_RenderMask");
                descriptor.vertexDescriptor = skinned ? skinnedDescriptor : vertexDescriptor;
                auto* attachment = descriptor.colorAttachments[0];
                attachment.pixelFormat = kLdrFormat;
                if (state < kMaskChannelStateCount) {
                    attachment.writeMask = (state & kMaskStateRed ? MTLColorWriteMaskRed : 0) |
                                           (state & kMaskStateGreen ? MTLColorWriteMaskGreen : 0) |
                                           (state & kMaskStateBlue ? MTLColorWriteMaskBlue : 0) |
                                           (state & kMaskStateAlpha ? MTLColorWriteMaskAlpha : 0);
                } else {
                    attachment.writeMask = MTLColorWriteMaskBlue;
                    attachment.blendingEnabled = YES;
                    attachment.rgbBlendOperation = MTLBlendOperationAdd;
                    attachment.sourceRGBBlendFactor = MTLBlendFactorDestinationColor;
                    attachment.destinationRGBBlendFactor = MTLBlendFactorOneMinusDestinationColor;
                }

                descriptor.depthAttachmentPixelFormat = kDepthFormatMtl();
                NSError* error = nil;
                postProcessMaskDraw[skinned][state] = [device newRenderPipelineStateWithDescriptor:descriptor
                                                                                             error:&error];
                if (!postProcessMaskDraw[skinned][state])
                    throw Gear::LoadError(std::string("post-process mask pipeline: ") +
                                          error.localizedDescription.UTF8String);
            }
        }

        id<MTLFunction> skinnedSfx = fn("rabbids/SfxMat", "FW_vs_Main_Skinning");
        for (u32 blend = 0; blend < kSfxBlendModeCount; blend++)
            sfxForwardSkinned[blend] = makeSfxPipeline(skinnedSfx, sfxForwardPs, kHdrFormat, blend, skinnedDescriptor);

        // A run-time object's skinned forward BasicRabbids layers (the zombies' eyes, hair and visors)
        id<MTLFunction> skinnedFw = fn("rabbids/basic", "FW_vs_Main_Skinning");
        for (u32 blend = 1; blend < kSfxBlendModeCount; blend++)
            forwardBasicSkinned[blend] =
                makeSfxPipeline(skinnedFw, fn("rabbids/basic", "FW_ps_Main"), kHdrFormat, blend, skinnedDescriptor);
        sfxGBufferSkinned = makePipeline(skinnedSfx, sfxGBufferPs, gbufferFormats, kDepthFormatMtl(), skinnedDescriptor,
                                         false, kStencilFormat, true);
        id<MTLFunction> projPs = fn("material/ProjectorMaterial", "FW_ps_Main");
        id<MTLFunction> projVs = fn("material/ProjectorMaterial", "FW_vs_Main");
        id<MTLFunction> projSkinnedVs = fn("material/ProjectorMaterial", "FW_vs_Main_Skinning");

        for (u32 blend = 0; blend < kSfxBlendModeCount; blend++) {
            projForward[blend] = makeSfxPipeline(projVs, projPs, kHdrFormat, blend, vertexDescriptor);
            projForwardSkinned[blend] = makeSfxPipeline(projSkinnedVs, projPs, kHdrFormat, blend, skinnedDescriptor);
        }

        gbufferDepthPass =
            makePipeline(quad, fn("zd/core/gbufferDepth", "fs_gbuffer_depth"), {}, kDepthFormatMtl(), nil);

        // A SelfIllum draw's pipeline shaped as a G-buffer draw's (its functions are the later pass' own: the same
        // vertex stage), for its depth-pass twin
        selfIllumGBuffer = makePipeline(fn("material/selfIllumOpaque", "VS_RenderSelfIllum"),
                                        fn("material/selfIllumOpaque", "PS_RenderSelfIllum"), gbufferFormats,
                                        kDepthFormatMtl(), vertexDescriptor, false, kStencilFormat, true);
    }

    {
        // Shafts: the slices screen-blended (0x10: INVDESTCOLOR / ONE), no culling
        MTLVertexDescriptor* shaftVertexDescriptor = [MTLVertexDescriptor vertexDescriptor];
        for (int attributeIndex = 0; attributeIndex < kShaftAttributeCount;
             attributeIndex++) {  // position, normal, UV0, UV1 (buildShaftMesh)
            shaftVertexDescriptor.attributes[attributeIndex].format =
                attributeIndex < 2 ? MTLVertexFormatFloat3 : MTLVertexFormatFloat2;
            shaftVertexDescriptor.attributes[attributeIndex].offset =
                attributeIndex < 2 ? kShaftVectorBytes * attributeIndex
                                   : kShaftUv0Offset + kShaftUvBytes * (attributeIndex - 2);
            shaftVertexDescriptor.attributes[attributeIndex].bufferIndex = 0;
        }

        shaftVertexDescriptor.layouts[0].stride = kShaftVertexStride;
        MTLRenderPipelineDescriptor* descriptor = [MTLRenderPipelineDescriptor new];
        descriptor.vertexFunction = fn("lighting/lightShaft", "vs_Main_Shaft");
        descriptor.fragmentFunction = fn("lighting/lightShaft", "ps_Main_Shaft");
        descriptor.vertexDescriptor = shaftVertexDescriptor;
        auto* attachment = descriptor.colorAttachments[0];
        attachment.pixelFormat = MTLPixelFormatRGB10A2Unorm;
        attachment.blendingEnabled = YES;
        attachment.sourceRGBBlendFactor = MTLBlendFactorOneMinusDestinationColor;
        attachment.destinationRGBBlendFactor = MTLBlendFactorOne;
        attachment.sourceAlphaBlendFactor = MTLBlendFactorOneMinusDestinationAlpha;
        attachment.destinationAlphaBlendFactor = MTLBlendFactorOne;
        NSError* error = nil;
        shaftPass = [device newRenderPipelineStateWithDescriptor:descriptor error:&error];
        if (!shaftPass) throw Gear::LoadError(std::string("shaft pipeline: ") + error.localizedDescription.UTF8String);
        shaftBlurH = makePipeline(quad, fn("lighting/lightShaft", "ps_Main_ShaftBlur"), {MTLPixelFormatRGBA8Unorm},
                                  noDepth, nil);
        shaftBlurV = makePipeline(quad, fn("lighting/lightShaft", "ps_Main_ShaftBlur"), {MTLPixelFormatRGB10A2Unorm},
                                  noDepth, nil);

        // The composite (0x4C7FA0): core/utils.fx tech_MulConst
        shaftComposite =
            makePipeline(quad, fn("core/utils", "ps_MulConst_Shaft"), {kHdrFormat}, kDepthFormatMtl(), nil);
        buildShaftMesh();
    }

    {
        // The CrackDirt decals: the scene's, and a run-time object's skinned ones (visual_items.mm)
        id<MTLFunction> decalVertexFunction = fn("rabbids/basic", "GM_vs_Main");
        id<MTLFunction> decalSkinnedVertexFunction = fn("rabbids/basic", "GM_vs_Main_Skinning");
        for (u32 blendMode = 0; blendMode < kDecalBlendModeCount; blendMode++)
            for (u32 targetMask = 0; targetMask < kDecalTargetCombinationCount; targetMask++) {
                decalPipelines[blendMode][targetMask] =
                    makeDecalPipeline(decalVertexFunction, vertexDescriptor, blendMode, targetMask);
                decalPipelinesSkinned[blendMode][targetMask] =
                    makeDecalPipeline(decalSkinnedVertexFunction, skinnedVertexDescriptor, blendMode, targetMask);
            }
    }

    setupTextureProjection();

    // The depth-stencil states
    MTLDepthStencilDescriptor* depthDescriptor = [MTLDepthStencilDescriptor new];
    depthDescriptor.depthCompareFunction = MTLCompareFunctionLess;
    depthDescriptor.depthWriteEnabled = YES;
    depthWrite = [device newDepthStencilStateWithDescriptor:depthDescriptor];
    depthDescriptor.depthWriteEnabled = NO;
    depthDescriptor.depthCompareFunction = MTLCompareFunctionAlways;
    depthAlways = [device newDepthStencilStateWithDescriptor:depthDescriptor];
    depthDescriptor.depthCompareFunction = MTLCompareFunctionLessEqual;
    depthDecal = [device newDepthStencilStateWithDescriptor:depthDescriptor];
    depthDescriptor.depthWriteEnabled = YES;
    depthLessEqualWrite = [device newDepthStencilStateWithDescriptor:depthDescriptor];
    depthDescriptor.depthWriteEnabled = NO;
    depthDescriptor.depthCompareFunction = MTLCompareFunctionAlways;
    depthOff = [device newDepthStencilStateWithDescriptor:depthDescriptor];
    depthDescriptor.depthWriteEnabled = YES;

    depthAlwaysWrite = [device newDepthStencilStateWithDescriptor:depthDescriptor];
    {
        // The G-buffer's draws (the list's begin 0x4BCD00, depth-stencil states 2 and 3 of 0x4ABA00's
        // table, 0x519050 / 0x519080): the reference written where the depth test passes (REPLACE; KEEP
        // otherwise), every bit read and written. The depth test is LESSEQUAL and nothing writes depth: the
        // list was drawn first with no colour by the "Z Color buffer" pass (0x4CA3C0, Renderer.mm), so a pixel
        // keeps the reference of the last of the draws at its nearest depth
        MTLDepthStencilDescriptor* gbufferDescriptor = [MTLDepthStencilDescriptor new];
        gbufferDescriptor.depthCompareFunction = MTLCompareFunctionLessEqual;
        gbufferDescriptor.depthWriteEnabled = NO;
        MTLStencilDescriptor* stencil = [MTLStencilDescriptor new];
        stencil.stencilCompareFunction = MTLCompareFunctionAlways;
        stencil.stencilFailureOperation = MTLStencilOperationKeep;
        stencil.depthFailureOperation = MTLStencilOperationKeep;
        stencil.depthStencilPassOperation = MTLStencilOperationReplace;
        stencil.readMask = kStencilAllBits;
        stencil.writeMask = kStencilAllBits;
        gbufferDescriptor.frontFaceStencil = stencil;
        gbufferDescriptor.backFaceStencil = stencil;
        gbufferStencil = [device newDepthStencilStateWithDescriptor:gbufferDescriptor];

        // A draw record whose mask lacks 0x4000 takes the pass's state 0 (compare ALWAYS, no depth
        // writes: the depth-stencil table of 0x4ABA00, mode 0) with the same stencil
        gbufferDescriptor.depthCompareFunction = MTLCompareFunctionAlways;
        gbufferDescriptor.depthWriteEnabled = NO;
        gbufferStencilNoDepth = [device newDepthStencilStateWithDescriptor:gbufferDescriptor];

        // The fog quad (0x4C3550) draws with the state of mode 10 (0x518F50): stencil EQUAL to reference 3 under the read
        // mask 3, nothing written (its ZERO on pass has the write mask `+0x6C7C` bit 3 gives, 0x5A2D00, which nothing
        // sets), depth ALWAYS. Bit 1 is the mark `0x5192A0` (state 8, 0x5190E0: REPLACE with 2 under write mask 2, depth
        // ALWAYS) puts on every pixel of the quad just before, so the test is the G-buffer's bit 0: the pixels a
        // G-buffer draw marked (reference 0x01, or 0x81 for the texture projectors' draws), not the sky, not a screen
        // the Z pass drew with no colour (M015: OT-0130)
        MTLDepthStencilDescriptor* fogDescriptor = [MTLDepthStencilDescriptor new];
        fogDescriptor.depthCompareFunction = MTLCompareFunctionAlways;
        fogDescriptor.depthWriteEnabled = NO;
        MTLStencilDescriptor* fogStencilTest = [MTLStencilDescriptor new];
        fogStencilTest.stencilCompareFunction = MTLCompareFunctionEqual;
        fogStencilTest.stencilFailureOperation = MTLStencilOperationKeep;
        fogStencilTest.depthFailureOperation = MTLStencilOperationKeep;
        fogStencilTest.depthStencilPassOperation = MTLStencilOperationKeep;
        fogStencilTest.readMask = kStencilGBufferBit;
        fogStencilTest.writeMask = 0;
        fogDescriptor.frontFaceStencil = fogStencilTest;
        fogDescriptor.backFaceStencil = fogStencilTest;
        fogStencil = [device newDepthStencilStateWithDescriptor:fogDescriptor];
    }

    // The samplers
    // The default texture sampler is the exe's filter code 4 on wrap (0x54D970): bilinear with the nearest mip, no
    // anisotropy, which 25,053 of the 25,482 textures say (the others are textureSampler's, Resources.mm)
    MTLSamplerDescriptor* repeatDescriptor = [MTLSamplerDescriptor new];
    repeatDescriptor.minFilter = MTLSamplerMinMagFilterLinear;
    repeatDescriptor.magFilter = MTLSamplerMinMagFilterLinear;
    repeatDescriptor.mipFilter = MTLSamplerMipFilterNearest;
    repeatDescriptor.sAddressMode = MTLSamplerAddressModeRepeat;
    repeatDescriptor.tAddressMode = MTLSamplerAddressModeRepeat;
    sampler = [device newSamplerStateWithDescriptor:repeatDescriptor];

    MTLSamplerDescriptor* shadowDescriptor = [MTLSamplerDescriptor new];
    shadowDescriptor.minFilter = MTLSamplerMinMagFilterLinear;
    shadowDescriptor.magFilter = MTLSamplerMinMagFilterLinear;
    shadowDescriptor.sAddressMode = MTLSamplerAddressModeClampToEdge;
    shadowDescriptor.tAddressMode = MTLSamplerAddressModeClampToEdge;
    shadowDescriptor.compareFunction = MTLCompareFunctionLessEqual;
    shadowSampler = [device newSamplerStateWithDescriptor:shadowDescriptor];

    // The post noise sampler (view+0x1428, 0x4823C0): point filtering, wrap.
    MTLSamplerDescriptor* pointWrapDescriptor = [MTLSamplerDescriptor new];
    pointWrapDescriptor.minFilter = MTLSamplerMinMagFilterNearest;
    pointWrapDescriptor.magFilter = MTLSamplerMinMagFilterNearest;
    pointWrapDescriptor.sAddressMode = MTLSamplerAddressModeRepeat;
    pointWrapDescriptor.tAddressMode = MTLSamplerAddressModeRepeat;
    pointWrapSampler = [device newSamplerStateWithDescriptor:pointWrapDescriptor];

    MTLSamplerDescriptor* clampDescriptor = [MTLSamplerDescriptor new];
    clampDescriptor.minFilter = MTLSamplerMinMagFilterLinear;
    clampDescriptor.magFilter = MTLSamplerMinMagFilterLinear;
    clampDescriptor.sAddressMode = MTLSamplerAddressModeClampToEdge;
    clampDescriptor.tAddressMode = MTLSamplerAddressModeClampToEdge;
    clampSampler = [device newSamplerStateWithDescriptor:clampDescriptor];

    // State 5 (bilinear, wrap): the bloom and DOF results in the main pass.
    MTLSamplerDescriptor* linearWrapDescriptor = [MTLSamplerDescriptor new];
    linearWrapDescriptor.minFilter = MTLSamplerMinMagFilterLinear;
    linearWrapDescriptor.magFilter = MTLSamplerMinMagFilterLinear;
    linearWrapDescriptor.sAddressMode = MTLSamplerAddressModeRepeat;
    linearWrapDescriptor.tAddressMode = MTLSamplerAddressModeRepeat;
    linearWrapSampler = [device newSamplerStateWithDescriptor:linearWrapDescriptor];

    // The 1x1 fallback textures: white, and a black cube
    MTLTextureDescriptor* whiteDescriptor =
        [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                           width:1
                                                          height:1
                                                       mipmapped:NO];

    white = [device newTextureWithDescriptor:whiteDescriptor];
    const u32 whitePixel = kOpaqueWhitePixel;
    [white replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&whitePixel bytesPerRow:kBytesPerPixel];
    fallbackMaterial.diffuse = white;

    MTLTextureDescriptor* blackCubeDescriptor =
        [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm size:1 mipmapped:NO];

    blackCube = [device newTextureWithDescriptor:blackCubeDescriptor];
    const u32 blackPixel = kOpaqueBlackPixel;
    for (int face = 0; face < kCubeFaceCount; face++) {
        [blackCube replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                     mipmapLevel:0
                           slice:face
                       withBytes:&blackPixel
                     bytesPerRow:kBytesPerPixel
                   bytesPerImage:kBytesPerPixel];
    }

    shadowMaps = makeShadowMaps(1);
    makeNoiseTexture();
    GpuLight noLight{};
    lightBuffer = [device newBufferWithBytes:&noLight length:sizeof(noLight) options:MTLResourceStorageModeShared];
}

id<MTLTexture> Renderer::Impl::makeTarget(MTLPixelFormat format, u32 w, u32 h) {
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                          width:w
                                                                                         height:h
                                                                                      mipmapped:NO];

    descriptor.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    descriptor.storageMode = MTLStorageModePrivate;
    return [device newTextureWithDescriptor:descriptor];
}

void Renderer::Impl::ensureTargets(u32 w, u32 h) {
    if (w == targetWidth && h == targetHeight) return;
    albedoRT = makeTarget(kAlbedoFormat, w, h);
    normalRT = makeTarget(kNormalFormat, w, h);
    precompRT = makeTarget(kPrecompFormat, w, h);
    lightParamsRT = makeTarget(kLightParamsFormat, w, h);
    depthRT = makeTarget(metalPixelFormat(kDepthFormat), w, h);
    stencilRT = makeTarget(kStencilFormat, w, h);
    hdrRT = makeTarget(kHdrFormat, w, h);
    copyRT = makeTarget(kHdrFormat, w, h);
    smogRT = makeTarget(MTLPixelFormatRGBA16Float, w, h);
    shaftRT = makeTarget(MTLPixelFormatRGB10A2Unorm, std::max(w / kShaftTargetDivisor, 1u),
                         std::max(h / kShaftTargetDivisor, 1u));
    shaftTempRT = makeTarget(MTLPixelFormatRGBA8Unorm, std::max(w / kShaftTargetDivisor, 1u),
                             std::max(h / kShaftTargetDivisor, 1u));
    sceneDepthRT = makeTarget(metalPixelFormat(kDepthFormat), w, h);

    sceneRT = makeTarget(kHdrFormat, w, h);
    aaRT = makeTarget(kHdrFormat, w, h);
    postRT = makeTarget(kHdrFormat, w, h);
    const u32 halfWidth = std::max(w / 2, 1u);
    const u32 halfHeight = std::max(h / 2, 1u);
    halfRT = makeTarget(kPackedFormat, halfWidth, halfHeight);
    dofRT = makeTarget(kLdrFormat, halfWidth, halfHeight);
    dofTempRT = makeTarget(kLdrFormat, halfWidth, halfHeight);
    bloomWidth = std::max(halfWidth / 2, 1u);
    bloomHeight = std::max(halfHeight / 2, 1u);
    zoomBlurRT = makeTarget(kLdrFormat, bloomWidth, bloomHeight);
    bloomRT[0] = makeTarget(kPackedFormat, bloomWidth, bloomHeight);
    bloomRT[1] = makeTarget(kLdrFormat, bloomWidth, bloomHeight);
    bloomRT[2] = makeTarget(kLdrFormat, bloomWidth, bloomHeight);

    // 0x4BAC30: "po_TempBloomTex" at half size with format 0, A8R8G8B8 (as RefractionPerturbationTex,
    // 0x51EEB0; PostProcessBuffer's A2R10G10B10 is format 0xF, 0x4B9120)
    lensRT = makeTarget(kLdrFormat, std::max(w / 2, 1u), std::max(h / 2, 1u));
    perturbationRT = makeTarget(kLdrFormat, w, h);
    ldrBloomRT = makeTarget(kLdrFormat, w, h);  // 0x4BAC30's batch buffer: po_TempBloomTex at the view's size
    targetWidth = w;
    targetHeight = h;
}

// The render encoders' remembered bindings (encoder_state.h).
//
// Who sets state on the encoders that go through the cache, which is what the cache's correctness
// rests on (every set below is by a renderer file; none is the exe's, this is the host layer):
//
// - The G-buffer pass (renderer.mm, encodeScene) is this cache's own: its pipeline, depth-stencil state,
//   stencil reference, cull mode, sampler 0, vertex slot 3 (the frame's lights) and the SplashRabbids skin
//   slots all go through it, as do the draw functions' (gbuffer.mm, forward.mm's bindSfx, visual_items.mm,
//   particles.mm), and its SplashRabbids draws use drawIndexedCached, which forgets nothing. The only
//   direct sets left on its encoder are the viewport, the bytes slots (1 and 2: never cached) and the
//   diffuse's own sampler in drawItem, which forgets sampler 0 after it.
// - The sun's shadow map (sun.mm) sets sampler 0 to the default sampler before its alpha-tested
//   casters, and texture 0 before a SplashRabbids caster's drawIndexed. drawItem remembers no sampler but
//   the default (the other value sampler 0 can take is the diffuse's own address modes: gbuffer.mm), and
//   drawIndexed forgets the textures.
// - The refraction pass (effects.mm) sets textures 0 and 1 before each drawIndexed / drawParticles,
//   which forget them.
// - The forward pass (forward.mm) is this cache's own, but for drawProjector (Projectors.mm),
//   which sets the pipeline, depth state, textures 0 to 5 and vertex slots 5 and 6: the pass forgets
//   them after the call.
// - The lens flares' pass (effects.mm, encodeLensFlares) is this cache's own: its pipeline, vertex slot 3,
//   sampler 0 and textures 1 and 2 go through it.
// - The pick pass (debug.mm) and the smog objects (renderer.mm) set a texture or the cull mode once before
//   any set through the cache.
// A new set of state outside the cache on one of these encoders goes through here, or forgets.
EncoderState& EncoderState::of(id<MTLRenderCommandEncoder> enc) {
    static thread_local EncoderState current;

    if (current.encoder_ != enc) {
        current = EncoderState();
        current.encoder_ = enc;
    }

    return current;
}

void EncoderState::pipeline(id<MTLRenderPipelineState> state) {
    if (pipelineKnown_ && pipeline_ == state && !disabled()) return;
    [encoder_ setRenderPipelineState:state];
    pipeline_ = state;
    pipelineKnown_ = true;
}

void EncoderState::depthStencil(id<MTLDepthStencilState> state) {
    if (depthStencilKnown_ && depthStencil_ == state && !disabled()) return;
    [encoder_ setDepthStencilState:state];
    depthStencil_ = state;
    depthStencilKnown_ = true;
}

void EncoderState::cullMode(MTLCullMode mode) {
    if (cullKnown_ && cullMode_ == mode && !disabled()) return;
    [encoder_ setCullMode:mode];
    cullMode_ = mode;
    cullKnown_ = true;
}

void EncoderState::stencilReference(u32 value) {
    if (stencilKnown_ && stencilReference_ == value && !disabled()) return;
    [encoder_ setStencilReferenceValue:value];
    stencilReference_ = value;
    stencilKnown_ = true;
}

void EncoderState::fragmentTexture(id<MTLTexture> texture, NSUInteger index) {
    if (index >= kFragmentTextures) {
        [encoder_ setFragmentTexture:texture atIndex:index];
        return;
    }

    const u32 bit = 1u << index;
    if ((textureKnown_ & bit) && textures_[index] == texture && !disabled()) return;
    [encoder_ setFragmentTexture:texture atIndex:index];
    textures_[index] = texture;
    textureKnown_ |= bit;
}

void EncoderState::fragmentSampler(id<MTLSamplerState> sampler, NSUInteger index) {
    if (index >= kFragmentSamplers) {
        [encoder_ setFragmentSamplerState:sampler atIndex:index];
        return;
    }

    const u32 bit = 1u << index;
    if ((samplerKnown_ & bit) && samplers_[index] == sampler && !disabled()) return;
    [encoder_ setFragmentSamplerState:sampler atIndex:index];
    samplers_[index] = sampler;
    samplerKnown_ |= bit;
}

void EncoderState::vertexBuffer(id<MTLBuffer> buffer, NSUInteger offset, NSUInteger index) {
    if (index >= kVertexBuffers) {
        [encoder_ setVertexBuffer:buffer offset:offset atIndex:index];
        return;
    }

    const u32 bit = 1u << index;
    if ((bufferKnown_ & bit) && buffers_[index] == buffer && !disabled()) {
        if (offsets_[index] == offset) return;

        // The same buffer at another offset: Metal's own call for it, which doesn't rebind the buffer
        [encoder_ setVertexBufferOffset:offset atIndex:index];
        offsets_[index] = offset;
        return;
    }

    [encoder_ setVertexBuffer:buffer offset:offset atIndex:index];
    buffers_[index] = buffer;
    offsets_[index] = offset;
    bufferKnown_ |= bit;
}

void EncoderState::forgetFragmentBindings() {
    textureKnown_ = 0;
    samplerKnown_ = 0;
}

void EncoderState::forgetFragmentSampler(NSUInteger index) {
    if (index < kFragmentSamplers) samplerKnown_ &= ~(1u << index);
}

void EncoderState::forgetVertexBuffers(u32 slotMask) { bufferKnown_ &= ~slotMask; }

void EncoderState::forgetPipeline() {
    pipelineKnown_ = false;
    depthStencilKnown_ = false;
}

}  // namespace Host::Render
