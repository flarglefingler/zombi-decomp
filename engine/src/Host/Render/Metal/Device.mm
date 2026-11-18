#include <cstdlib>

#include "Render/Metal/RendererImpl.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Render/Metal/Device.h"

// Device (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   device.mm                          (no class of its own)
//   encoder_state.mm                   (no class of its own)

namespace Host::Render {

// The device side: shader libraries, pipelines, depth states, samplers and render targets.
// A shader function: fn("rabbids/basic", "GM_vs_Main") is GM_vs_Main in rabbids/basic.metal.
id<MTLLibrary> Renderer::Impl::shaderLibrary(const char* file) {
    auto it = shaderLibraries.find(file);
    if (it == shaderLibraries.end()) {
        NSError* error = nil;
        NSURL* url = [NSURL fileURLWithPath:@((shaderDir + "/" + file + ".metallib").c_str())];
        id<MTLLibrary> lib = [device newLibraryWithURL:url error:&error];

        if (!lib)
            throw Gear::LoadError(Gear::format("shader library %s: %s", file, error.localizedDescription.UTF8String));
        it = shaderLibraries.emplace(file, lib).first;
    }

    return it->second;
}

id<MTLFunction> Renderer::Impl::fn(const char* file, const char* name) {
    id<MTLFunction> f = [shaderLibrary(file) newFunctionWithName:@(name)];
    if (!f) throw Gear::LoadError(Gear::format("shader library %s has no function %s", file, name));
    return f;
}

id<MTLComputePipelineState> Renderer::Impl::makeCompute(id<MTLFunction> f) {
    NSError* error = nil;
    id<MTLComputePipelineState> p = [device newComputePipelineStateWithFunction:f error:&error];
    if (!p)
        throw Gear::LoadError(
            Gear::format("pipeline %s: %s", f.name.UTF8String, error.localizedDescription.UTF8String));

    return p;
}

id<MTLRenderPipelineState> Renderer::Impl::makePipeline(id<MTLFunction> vs, id<MTLFunction> fs,
                                                        std::initializer_list<MTLPixelFormat> colors,
                                                        MTLPixelFormat depth, MTLVertexDescriptor* vd, bool blend,
                                                        MTLPixelFormat stencil) {
    MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = vs;
    pd.fragmentFunction = fs;
    pd.vertexDescriptor = vd;
    int i = 0;
    for (MTLPixelFormat f : colors) pd.colorAttachments[i++].pixelFormat = f;
    pd.depthAttachmentPixelFormat = depth;
    pd.stencilAttachmentPixelFormat = stencil;
    if (blend) {
        auto* c = pd.colorAttachments[0];
        c.blendingEnabled = YES;
        c.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        c.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        c.sourceAlphaBlendFactor = MTLBlendFactorOne;
        c.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    }

    NSError* error = nil;
    id<MTLRenderPipelineState> p = [device newRenderPipelineStateWithDescriptor:pd error:&error];
    if (!p)
        throw Gear::LoadError(Gear::format("pipeline %s/%s: %s", vs.name.UTF8String, fs ? fs.name.UTF8String : "-",
                                           error.localizedDescription.UTF8String));

    return p;
}

// CrackDirt blend states (0x4EF9A0): alpha blend, additive, or multiply; each target
// written (RGB only) only when the decal has the matching texture.
// vs: rabbids/basic.metal's GM_vs_Main, or GM_vs_Main_Skinning for a run-time object's skinned decal
id<MTLRenderPipelineState> Renderer::Impl::makeDecalPipeline(id<MTLFunction> vs, MTLVertexDescriptor* vd, u32 blendMode,
                                                             u32 targets) {
    MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = vs;
    pd.fragmentFunction = fn("material/crackDirt", "ps_CrackDirt_GBufferMonoPass");
    pd.vertexDescriptor = vd;
    const MTLPixelFormat formats[4] = {kAlbedoFormat, kNormalFormat, kPrecompFormat, kLightParamsFormat};
    const u32 targetBit[4] = {1, 4, 0, 2};  // albedo, normal, precomputed lighting, light params

    for (int i = 0; i < 4; i++) {
        auto* c = pd.colorAttachments[i];
        c.pixelFormat = formats[i];
        bool on = targetBit[i] && (targets & targetBit[i]);
        c.writeMask =
            on ? (MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue) : MTLColorWriteMaskNone;
        if (!on) continue;
        c.blendingEnabled = YES;
        switch (blendMode) {
            case 0:
                c.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
                c.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
                break;
            case 1:
                c.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
                c.destinationRGBBlendFactor = MTLBlendFactorOne;
                break;
            default:
                c.sourceRGBBlendFactor = MTLBlendFactorZero;
                c.destinationRGBBlendFactor = MTLBlendFactorSourceColor;
                break;
        }
    }

    pd.depthAttachmentPixelFormat = kDepthFormatMtl();
    pd.stencilAttachmentPixelFormat = kStencilFormat;  // drawn in the G-buffer pass
    NSError* error = nil;
    id<MTLRenderPipelineState> p = [device newRenderPipelineStateWithDescriptor:pd error:&error];
    if (!p) throw Gear::LoadError(Gear::format("decal pipeline: %s", error.localizedDescription.UTF8String));

    return p;
}

// SplashRabbids blend states 0x25..0x28 (0x4ABA00): colour by blend mode, alpha Zero /
// InvSrcAlpha; mode 0 = blend state 0 (no blending).
id<MTLRenderPipelineState> Renderer::Impl::makeSfxPipeline(id<MTLFunction> vs, id<MTLFunction> fs, MTLPixelFormat color,
                                                           u32 blendMode, MTLVertexDescriptor* vd) {
    MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
    pd.vertexFunction = vs;
    pd.fragmentFunction = fs;
    pd.vertexDescriptor = vd;
    pd.depthAttachmentPixelFormat = kDepthFormatMtl();
    auto* c = pd.colorAttachments[0];
    c.pixelFormat = color;
    if (blendMode != 0) {
        static const MTLBlendFactor src[5] = {MTLBlendFactorOne, MTLBlendFactorSourceAlpha, MTLBlendFactorOne,
                                              MTLBlendFactorSourceAlpha, MTLBlendFactorOne};
        static const MTLBlendFactor dst[5] = {MTLBlendFactorZero, MTLBlendFactorOneMinusSourceAlpha,
                                              MTLBlendFactorOneMinusSourceAlpha, MTLBlendFactorOne, MTLBlendFactorOne};

        c.blendingEnabled = YES;
        c.sourceRGBBlendFactor = src[blendMode];
        c.destinationRGBBlendFactor = dst[blendMode];
        c.sourceAlphaBlendFactor = MTLBlendFactorZero;
        c.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    }

    NSError* error = nil;
    id<MTLRenderPipelineState> p = [device newRenderPipelineStateWithDescriptor:pd error:&error];
    if (!p)
        throw Gear::LoadError(Gear::format("pipeline %s/%s: %s", vs.name.UTF8String, fs.name.UTF8String,
                                           error.localizedDescription.UTF8String));

    return p;
}

Renderer::Impl::Impl(id<MTLDevice> dev, const std::string& shaderDir) : device(dev), shaderDir(shaderDir) {
    debug.profile = Gear::switchGet("ZD_PROFILE") != nullptr;
    if (debug.profile) {
        profilerStore = GpuProfiler::create(device);
        profiler = profilerStore.get();
        debug.profile = profiler != nullptr;
    }

    queue = [device newCommandQueue];

    // The switches read every frame (DebugSettings), first from the environment
    if (const char* v = Gear::switchGet("ZD_DEBUG_VIEW")) debug.debugView = u32(std::atoi(v));
    if (const char* v = Gear::switchGet("ZD_SECTION_Z")) debug.sectionCut = f32(std::atof(v));
    debug.toneMap = Gear::switchGet("ZD_TONEMAP") != nullptr;
    debug.noBloom = Gear::switchGet("ZD_NO_BLOOM") != nullptr;
    debug.lightCulling = Gear::switchGet("ZD_NO_LIGHT_CULL") == nullptr;
    debug.frustumCulling = Gear::switchGet("ZD_NO_FRUSTUM_CULL") == nullptr;
    debug.sectors = Gear::switchGet("ZD_NO_SECTORS") == nullptr;
    debug.occluders = Gear::switchGet("ZD_NO_OCCLUDERS") == nullptr;
    debug.viewDistances = Gear::switchGet("ZD_NO_VIEW_DISTANCE") == nullptr;
    debug.logSectors = Gear::switchGet("ZD_LOG_SECTORS") != nullptr;
    debug.logFlareVolumes = Gear::switchGet("ZD_LOG_FLARE_VOLUMES") != nullptr;
    if (const char* v = Gear::switchGet("ZD_LOG_ITEMS")) debug.logItems = *v ? v : "1";
    if (const char* v = Gear::switchGet("ZD_SMOG_SCALE")) debug.smogScale = f32(std::atof(v));
    debug.noSfx = Gear::switchGet("ZD_NO_SFX") != nullptr;
    debug.noParticles = Gear::switchGet("ZD_NO_PARTICLES") != nullptr;
    debug.noRefraction = Gear::switchGet("ZD_NO_REFRACTION") != nullptr;
    debug.noRemanence = Gear::switchGet("ZD_NO_REMANENCE") != nullptr;
    debug.noVignetteBlend = Gear::switchGet("ZD_NO_VIGNETTE_BLEND") != nullptr;
    if (const char* v = Gear::switchGet("ZD_SHOW_COLLISION")) debug.collision = u32(std::max(0, std::atoi(v)));
    if (const char* v = Gear::switchGet("ZD_SHOW_NAVMESH")) {
        debug.navMesh = true;
        debug.navLayer = u32(std::max(0, std::atoi(v)));
    }

    if (const char* v = Gear::switchGet("ZD_NAVMESH_DEPTH")) debug.navDepthTest = std::atoi(v) != 0;

    // Read at the level's load
    srgbAllGammaTextures = Gear::switchGet("ZD_SRGB_COLOR_MAPS") != nullptr;
    firstLayerOnly = Gear::switchGet("ZD_FIRST_LAYER") != nullptr;
    envCapture = Gear::switchGet("ZD_NO_ENV_CAPTURE") == nullptr;

    // the retired deviation #1: the Wii U look, off by default
    if (Gear::switchGet("ZD_RESTORE_VIGNETTE")) options.restoreVignette = true;
    if (Gear::switchGet("ZD_PC_NORMALS")) options.normalMaps = false;
    if (Gear::switchGet("ZD_RESTORE_LENS_DIRT")) options.restoreLensDirt = true;  // an enhancement, not the PC look
    if (const char* v = Gear::switchGet("ZD_LENS_DIRT_STRENGTH")) options.lensDirtStrength = f32(std::atof(v));

    MTLVertexDescriptor* vd = [MTLVertexDescriptor vertexDescriptor];
    const NSUInteger offsets[6] = {offsetof(LyN::K3D::Vertex, position), offsetof(LyN::K3D::Vertex, normal),
                                   offsetof(LyN::K3D::Vertex, uv0),      offsetof(LyN::K3D::Vertex, uv1),
                                   offsetof(LyN::K3D::Vertex, tangent),  offsetof(LyN::K3D::Vertex, color)};
    const MTLVertexFormat formats[6] = {MTLVertexFormatFloat3, MTLVertexFormatFloat3, MTLVertexFormatFloat2,
                                        MTLVertexFormatFloat2, MTLVertexFormatFloat4, MTLVertexFormatFloat4};

    for (int i = 0; i < 6; i++) {
        vd.attributes[i].format = formats[i];
        vd.attributes[i].offset = offsets[i];
        vd.attributes[i].bufferIndex = 0;
    }

    vd.layouts[0].stride = sizeof(LyN::K3D::Vertex);
    gbufferVertexDescriptor = vd;

    auto gbuf = {kAlbedoFormat, kNormalFormat, kPrecompFormat, kLightParamsFormat};
    const MTLPixelFormat noDepth = MTLPixelFormatInvalid;
    id<MTLFunction> quad = fn("core/utils", "vs_Copy");  // the full-screen passes' vertex stage
    id<MTLFunction> basicGM = fn("rabbids/basic", "GM_vs_Main");

    gbufferOpaque =
        makePipeline(basicGM, fn("rabbids/basic", "GM_ps_Main"), gbuf, kDepthFormatMtl(), vd, false, kStencilFormat);
    gbufferMask = makePipeline(basicGM, fn("rabbids/basic", "GM_ps_Main_AlphaTest"), gbuf, kDepthFormatMtl(), vd, false,
                               kStencilFormat);
    basicOpaquePass = makePipeline(fn("material/basicOpaque", "GM_vs_Main"), fn("material/basicOpaque", "GM_ps_Main"),
                                   gbuf, kDepthFormatMtl(), vd, false, kStencilFormat);
    for (u32 b = 1; b < 5; b++)
        forwardBasic[b] =
            makeSfxPipeline(fn("rabbids/basic", "FW_vs_Main"), fn("rabbids/basic", "FW_ps_Main"), kHdrFormat, b, vd);
    vertexTransparencyPass =
        makeSfxPipeline(fn("material/vertexTransparency", "vs_Transparency_Vertex"),
                        fn("material/vertexTransparency", "ps_Transparency_Vertex_Scene"), kHdrFormat, 1, vd);
    vertexNoLightingPass =
        makeSfxPipeline(fn("material/vertexTransparency", "vs_Transparency_NoLighting_Scene"),
                        fn("material/vertexTransparency", "ps_Transparency_Vertex_Scene"), kHdrFormat, 1, vd);
    selfIllumPass = makeSfxPipeline(fn("material/selfIllumOpaque", "VS_RenderSelfIllum"),
                                    fn("material/selfIllumOpaque", "PS_RenderSelfIllum"), kHdrFormat, 0, vd);
    trailPass = makePipeline(fn("material/vertexTransparency", "vs_Transparency_NoLighting"),
                             fn("material/vertexTransparency", "ps_Transparency_Vertex"), {kHdrFormat},
                             kDepthFormatMtl(), nil, true);
    skyPass = makePipeline(fn("material/skyMat", "vs_SkyMatMain"), fn("material/skyMat", "ps_SkyMatMain"), {kHdrFormat},
                           kDepthFormatMtl(), vd);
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
        MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = quad;
        pd.fragmentFunction = fn("lighting/ambientOcclusion", "ps_Main_AmbientOcclusion16");
        auto* c = pd.colorAttachments[0];
        c.pixelFormat = MTLPixelFormatR8Unorm;
        c.blendingEnabled = YES;
        c.sourceRGBBlendFactor = c.destinationRGBBlendFactor = MTLBlendFactorOne;
        c.sourceAlphaBlendFactor = c.destinationAlphaBlendFactor = MTLBlendFactorOne;
        NSError* error = nil;
        aoComputeAddPass = [device newRenderPipelineStateWithDescriptor:pd error:&error];
        if (!aoComputeAddPass) LOG_ERROR("ambient AO pipeline: %s", error.localizedDescription.UTF8String);
    }

    envPackPass = makePipeline(quad, fn("zd/lighting/environmentLight", "fs_env_pack"), {MTLPixelFormatRGB10A2Unorm},
                               noDepth, nil);
    envFilterPass = makePipeline(quad, fn("lighting/environmentLight", "EnvFilterMainPS"), {MTLPixelFormatRGB10A2Unorm},
                                 noDepth, nil);
    envCopyPass =
        makePipeline(quad, fn("lighting/environmentLight", "EnvCopyMainPS"), {MTLPixelFormatRGBA8Unorm}, noDepth, nil);
    lightCullPass = makeCompute(fn("zd/lighting/lightCulling", "cs_cull_lights"));
    tileMasks = [device newBufferWithLength:4 options:MTLResourceStorageModePrivate];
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
        MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = quad;
        pd.fragmentFunction = fn("postprocess/postprocess_main", "PS_RemanenceCopy");
        auto* c = pd.colorAttachments[0];
        c.pixelFormat = kLdrFormat;
        c.blendingEnabled = YES;
        c.sourceRGBBlendFactor = c.sourceAlphaBlendFactor = MTLBlendFactorBlendColor;
        c.destinationRGBBlendFactor = c.destinationAlphaBlendFactor = MTLBlendFactorOneMinusBlendColor;
        NSError* error = nil;
        remanenceBlend = [device newRenderPipelineStateWithDescriptor:pd error:&error];
        if (!remanenceBlend)
            throw Gear::LoadError(std::string("remanence pipeline: ") + error.localizedDescription.UTF8String);
    }

    aaPass = makePipeline(quad, fn("postprocess/postprocess_main", "PS_EdgeSmooth"), {kHdrFormat}, noDepth, nil);
    {
        // Fog blend: src * (1 - a) + dst * a (InvSrcAlpha / SrcAlpha), RGB only
        MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = quad;
        pd.fragmentFunction = fn("core/fog", "ps_Fog_Smog");
        auto* c = pd.colorAttachments[0];
        c.pixelFormat = kHdrFormat;
        c.blendingEnabled = YES;
        c.sourceRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        c.destinationRGBBlendFactor = MTLBlendFactorSourceAlpha;
        c.writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
        NSError* error = nil;
        fogPass = [device newRenderPipelineStateWithDescriptor:pd error:&error];
        if (fogPass) {  // Smog Final: the same blend (state 42)
            pd.fragmentFunction = fn("rabbids/smog", "ps_2D");
            smogFinalPass = [device newRenderPipelineStateWithDescriptor:pd error:&error];
        }

        if (fogPass && smogFinalPass) {  // Smog Objects (0x4FCCC0's blend state): max, max, max, add
            MTLRenderPipelineDescriptor* sd = [MTLRenderPipelineDescriptor new];
            sd.vertexFunction = fn("rabbids/smog", "vs_3D");
            sd.fragmentFunction = fn("rabbids/smog", "ps_3D");
            sd.vertexDescriptor = vd;
            auto* a = sd.colorAttachments[0];
            a.pixelFormat = MTLPixelFormatRGBA16Float;  // A16B16G16R16F
            a.blendingEnabled = YES;
            a.rgbBlendOperation = MTLBlendOperationMax;
            a.alphaBlendOperation = MTLBlendOperationAdd;
            a.sourceRGBBlendFactor = a.destinationRGBBlendFactor = MTLBlendFactorOne;
            a.sourceAlphaBlendFactor = a.destinationAlphaBlendFactor = MTLBlendFactorOne;
            smogObjectsPass = [device newRenderPipelineStateWithDescriptor:sd error:&error];
        }

        if (!fogPass) throw Gear::LoadError(std::string("fog pipeline: ") + error.localizedDescription.UTF8String);
    }

    postPassHdr = makePipeline(quad, fn("postprocess/postprocess_main", "PS_Main"), {kHdrFormat}, noDepth, nil);
    chromaticPass = makePipeline(quad, fn("postprocess/postprocess_main", "PS_Main_ChromaticAberration"),
                                 {MTLPixelFormat(kColorFormat)}, noDepth, nil);
    dofBorder = makePipeline(quad, fn("postprocess/postprocess_main", "PS_DOF_BorderPass"), {kLdrFormat}, noDepth, nil);
    dofBlur = makePipeline(quad, fn("postprocess/postprocess_main", "PS_DOF_BlurPass"), {kLdrFormat}, noDepth, nil);
    postPass =
        makePipeline(quad, fn("postprocess/postprocess_main", "PS_Main"), {MTLPixelFormat(kColorFormat)}, noDepth, nil);
    gammaPass =
        makePipeline(quad, fn("zd/core/gamma", "ps_DisplayGamma"), {MTLPixelFormat(kColorFormat)}, noDepth, nil);
    viewportPass =
        makePipeline(quad, fn("zd/core/gamma", "ps_DisplayViewport"), {MTLPixelFormat(kColorFormat)}, noDepth, nil);

    {
        // Blend state 14 (0x4ABA00): SrcAlpha / One, into the A8R8G8B8 lens flare buffer (lensRT).
        // A fixed-point target takes the pixel shader's colour and alpha clamped to 0..1 before
        // the blend and saturates the sum, in Direct3D 9 as in Metal: an element's colour above 1
        // (intensity * 0.25 up to 4) and alpha above 1 (up to 4) count as 1.
        MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = fn("lighting/lensFlare", "VS_Main");
        pd.fragmentFunction = fn("lighting/lensFlare", "PS_LensFlare_Render");
        auto* c = pd.colorAttachments[0];
        c.pixelFormat = kLdrFormat;
        c.blendingEnabled = YES;
        c.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
        c.destinationRGBBlendFactor = MTLBlendFactorOne;
        c.sourceAlphaBlendFactor = MTLBlendFactorOne;
        c.destinationAlphaBlendFactor = MTLBlendFactorOne;
        NSError* error = nil;
        flarePass = [device newRenderPipelineStateWithDescriptor:pd error:&error];
        if (!flarePass) throw Gear::LoadError(std::string("flare pipeline: ") + error.localizedDescription.UTF8String);
        MTLRenderPipelineDescriptor* qd = [MTLRenderPipelineDescriptor new];
        qd.vertexFunction = fn("lighting/lensFlare", "VS_3D");
        qd.fragmentFunction = fn("lighting/lensFlare", "PS_LensFlare_OcclQuery");
        qd.depthAttachmentPixelFormat = kDepthFormatMtl();
        flareQueryPass = [device newRenderPipelineStateWithDescriptor:qd error:&error];
        if (!flareQueryPass)
            throw Gear::LoadError(std::string("flare query pipeline: ") + error.localizedDescription.UTF8String);
        flareVisibilityPass = makeCompute(fn("zd/lighting/lensFlare", "cs_flare_visibility"));
        dirtRestorePass = makeCompute(fn("zd/lighting/lensFlare", "cs_restore_lens_dirt"));
    }

    id<MTLFunction> sfxForwardPs = fn("rabbids/SfxMat", "FW_ps_Main");
    id<MTLFunction> sfxOnlyRefractPs = fn("rabbids/SfxMat", "FW_ps_OnlyRefract");
    id<MTLFunction> sfxCopyPs = fn("rabbids/SfxMat", "BackBufferCopy_ps_Main");
    id<MTLFunction> sfxGBufferPs = fn("rabbids/SfxMat", "GM_ps_Main");
    id<MTLFunction> sfxVs = fn("rabbids/SfxMat", "FW_vs_Main");

    for (u32 b = 0; b < 5; b++) sfxForward[b] = makeSfxPipeline(sfxVs, sfxForwardPs, kHdrFormat, b, vd);
    sfxOnlyRefract = makeSfxPipeline(sfxVs, sfxOnlyRefractPs, kHdrFormat, 0, vd);
    sfxCopy = makeSfxPipeline(sfxVs, sfxCopyPs, kHdrFormat, 0, vd);
    sfxGBuffer = makePipeline(sfxVs, sfxGBufferPs, gbuf, kDepthFormatMtl(), vd, false, kStencilFormat);
    {
        // vfx::ParticleVertex
        MTLVertexDescriptor* pvd = [MTLVertexDescriptor vertexDescriptor];
        const NSUInteger poff[5] = {
            offsetof(LyN::Particles::ParticleVertex, position), offsetof(LyN::Particles::ParticleVertex, uv),
            offsetof(LyN::Particles::ParticleVertex, normal), offsetof(LyN::Particles::ParticleVertex, life),
            offsetof(LyN::Particles::ParticleVertex, color)};
        const MTLVertexFormat pfmt[5] = {MTLVertexFormatFloat3, MTLVertexFormatFloat2, MTLVertexFormatFloat3,
                                         MTLVertexFormatFloat, MTLVertexFormatUChar4Normalized};

        for (int i = 0; i < 5; i++) {
            pvd.attributes[i].format = pfmt[i];
            pvd.attributes[i].offset = poff[i];
            pvd.attributes[i].bufferIndex = 0;
        }

        pvd.layouts[0].stride = sizeof(LyN::Particles::ParticleVertex);
        id<MTLFunction> psfxVs = fn("rabbids/SfxMat", "FW_vs_Main_Particle");
        for (u32 b = 0; b < 5; b++) psfxForward[b] = makeSfxPipeline(psfxVs, sfxForwardPs, kHdrFormat, b, pvd);

        // The GPU sprite packs (material/GPUSprite.fx tech_Forward): the same four blend states,
        // the sprites pulled from their records (Particles.mm)
        id<MTLFunction> gpuSpriteVs = fn("material/GPUSprite", "FW_vs_Main");
        id<MTLFunction> gpuSpritePs = fn("material/GPUSprite", "FW_ps_Main");
        for (u32 b = 0; b < 5; b++) gpuSpritePass[b] = makeSfxPipeline(gpuSpriteVs, gpuSpritePs, kHdrFormat, b, nil);
        psfxOnlyRefract = makeSfxPipeline(psfxVs, sfxOnlyRefractPs, kHdrFormat, 0, pvd);
        psfxCopy = makeSfxPipeline(psfxVs, sfxCopyPs, kHdrFormat, 0, pvd);
        psfxGBuffer = makePipeline(psfxVs, sfxGBufferPs, gbuf, kDepthFormatMtl(), pvd, false, kStencilFormat);
        refractionParticlePass =
            makePipeline(fn("postprocess/refraction_3DPass", "vs_Refraction_Particle"),
                         fn("postprocess/refraction_3DPass", "ps_Refraction"), {kLdrFormat}, kDepthFormatMtl(), pvd);
    }

    // Blend state 0: opaque, every channel written (the list's begin 0x4C9B60)
    refractionPass =
        makePipeline(fn("postprocess/refraction_3DPass", "vs_Refraction"),
                     fn("postprocess/refraction_3DPass", "ps_Refraction"), {kLdrFormat}, kDepthFormatMtl(), vd);

    // The LDR bloom batch buffer (AmbientOcclusionBloom.mm): the K3D_material_LDRBloom layers added into it, then it is added
    // to the bloom's brightpass result
    ldrBloomDraw =
        makePipeline(fn("postprocess/LDRBloom_3DPass", "vs_RenderBloom3D"),
                     fn("postprocess/LDRBloom_3DPass", "ps_RenderBloom3D"), {kLdrFormat}, kDepthFormatMtl(), vd);
    ldrBloomComposite =
        makePipeline(quad, fn("postprocess/LDRBloom_3DPass", "ps_LdrBloomComposite"), {kLdrFormat}, noDepth, nil);
    shadow = makePipeline(fn("lighting/shadowMap", "vs_Main_ShadowMapDB"), nil, {}, kShadowFormat, vd);
    shadowMask = makePipeline(fn("lighting/shadowMap", "vs_Main_ShadowMapDB_Mask"),
                              fn("lighting/shadowMap", "ps_Main_ShadowMapDB_Mask"), {}, kShadowFormat, vd);

    // The sun's cascades' viewport clear and its screen shadow mask (sun.mm)
    sunClearPass = makePipeline(fn("lighting/shadowMap", "zd_vs_ClearDepth"), nil, {}, kShadowFormat, nil);
    sunMaskPass = makePipeline(quad, fn("lighting/shadowFiltering", "ps_Main_SunShadow_FilteringMediumDB"),
                               {MTLPixelFormatR8Unorm}, noDepth, nil);
    shadowSfxPass = makePipeline(fn("rabbids/SfxMat", "ZOnly_vs_Main"), fn("rabbids/SfxMat", "ZOnly_ps_Main"), {},
                                 kShadowFormat, vd);

    {
        // The skinned draws (visual_items.mm, include/OpGeom.h): k3d::Vertex, then the blend
        // stream (k3d::BlendVertex) in buffer 5, the palette in buffer 6
        MTLVertexDescriptor* svd = [vd copy];
        svd.attributes[6].format = MTLVertexFormatFloat4;
        svd.attributes[6].offset = offsetof(LyN::K3D::BlendVertex, weights);
        svd.attributes[6].bufferIndex = 5;
        svd.attributes[7].format = MTLVertexFormatUChar4;
        svd.attributes[7].offset = offsetof(LyN::K3D::BlendVertex, indices);
        svd.attributes[7].bufferIndex = 5;
        svd.layouts[5].stride = sizeof(LyN::K3D::BlendVertex);
        skinnedVertexDescriptor = svd;
        id<MTLFunction> skinnedGM = fn("rabbids/basic", "GM_vs_Main_Skinning");
        gbufferOpaqueSkinned = makePipeline(skinnedGM, fn("rabbids/basic", "GM_ps_Main"), gbuf, kDepthFormatMtl(), svd,
                                            false, kStencilFormat);
        gbufferMaskSkinned = makePipeline(skinnedGM, fn("rabbids/basic", "GM_ps_Main_AlphaTest"), gbuf,
                                          kDepthFormatMtl(), svd, false, kStencilFormat);
        shadowSkinned =
            makePipeline(fn("lighting/shadowMap", "vs_Main_ShadowMapDB_Skinning"), nil, {}, kShadowFormat, svd);
        shadowMaskSkinned = makePipeline(fn("lighting/shadowMap", "vs_Main_ShadowMapDB_Mask_Skinning"),
                                         fn("lighting/shadowMap", "ps_Main_ShadowMapDB_Mask"), {}, kShadowFormat, svd);

        // The post-process mask's draws (PostProcessing.mm, 0x4F3E90): one blend state per set of channels written, its
        // colour-write mask; the 17th is the +0x17C = 4 layers' own (0x4F3E90's last: DestColor / InvDestColor, B only)
        for (int skinned = 0; skinned < 2; skinned++) {
            id<MTLFunction> maskVs =
                fn("postprocess/LDRBloom_3DPass", skinned ? "vs_RenderMask_Skinning" : "vs_RenderMask");
            for (u32 state = 0; state < 17; state++) {
                MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
                pd.vertexFunction = maskVs;
                pd.fragmentFunction = fn("postprocess/LDRBloom_3DPass", "ps_RenderMask");
                pd.vertexDescriptor = skinned ? svd : vd;
                auto* c = pd.colorAttachments[0];
                c.pixelFormat = kLdrFormat;
                if (state < 16) {
                    c.writeMask = (state & 1 ? MTLColorWriteMaskRed : 0) | (state & 2 ? MTLColorWriteMaskGreen : 0) |
                                  (state & 4 ? MTLColorWriteMaskBlue : 0) | (state & 8 ? MTLColorWriteMaskAlpha : 0);
                } else {
                    c.writeMask = MTLColorWriteMaskBlue;
                    c.blendingEnabled = YES;
                    c.rgbBlendOperation = MTLBlendOperationAdd;
                    c.sourceRGBBlendFactor = MTLBlendFactorDestinationColor;
                    c.destinationRGBBlendFactor = MTLBlendFactorOneMinusDestinationColor;
                }

                pd.depthAttachmentPixelFormat = kDepthFormatMtl();
                NSError* error = nil;
                postProcessMaskDraw[skinned][state] = [device newRenderPipelineStateWithDescriptor:pd error:&error];
                if (!postProcessMaskDraw[skinned][state])
                    throw Gear::LoadError(std::string("post-process mask pipeline: ") +
                                          error.localizedDescription.UTF8String);
            }
        }

        id<MTLFunction> skinnedSfx = fn("rabbids/SfxMat", "FW_vs_Main_Skinning");
        for (u32 b = 0; b < 5; b++)
            sfxForwardSkinned[b] = makeSfxPipeline(skinnedSfx, sfxForwardPs, kHdrFormat, b, svd);

        // A run-time object's skinned forward BasicRabbids layers (the zombies' eyes, hair and visors)
        id<MTLFunction> skinnedFw = fn("rabbids/basic", "FW_vs_Main_Skinning");
        for (u32 b = 1; b < 5; b++)
            forwardBasicSkinned[b] = makeSfxPipeline(skinnedFw, fn("rabbids/basic", "FW_ps_Main"), kHdrFormat, b, svd);
        sfxGBufferSkinned = makePipeline(skinnedSfx, sfxGBufferPs, gbuf, kDepthFormatMtl(), svd, false, kStencilFormat);
        id<MTLFunction> projPs = fn("material/ProjectorMaterial", "FW_ps_Main");
        id<MTLFunction> projVs = fn("material/ProjectorMaterial", "FW_vs_Main");
        id<MTLFunction> projSkinnedVs = fn("material/ProjectorMaterial", "FW_vs_Main_Skinning");

        for (u32 b = 0; b < 5; b++) {
            projForward[b] = makeSfxPipeline(projVs, projPs, kHdrFormat, b, vd);
            projForwardSkinned[b] = makeSfxPipeline(projSkinnedVs, projPs, kHdrFormat, b, svd);
        }

        gbufferDepthPass =
            makePipeline(quad, fn("zd/core/gbufferDepth", "fs_gbuffer_depth"), {}, kDepthFormatMtl(), nil);
    }

    {
        // Shafts: the slices screen-blended (0x10: INVDESTCOLOR / ONE), no culling
        MTLVertexDescriptor* sv = [MTLVertexDescriptor vertexDescriptor];
        for (int a = 0; a < 4; a++) {  // position, normal, UV0, UV1 (buildShaftMesh)
            sv.attributes[a].format = a < 2 ? MTLVertexFormatFloat3 : MTLVertexFormatFloat2;
            sv.attributes[a].offset = a < 2 ? 12 * a : 24 + 8 * (a - 2);
            sv.attributes[a].bufferIndex = 0;
        }

        sv.layouts[0].stride = 40;
        MTLRenderPipelineDescriptor* pd = [MTLRenderPipelineDescriptor new];
        pd.vertexFunction = fn("lighting/lightShaft", "vs_Main_Shaft");
        pd.fragmentFunction = fn("lighting/lightShaft", "ps_Main_Shaft");
        pd.vertexDescriptor = sv;
        auto* c = pd.colorAttachments[0];
        c.pixelFormat = MTLPixelFormatRGB10A2Unorm;
        c.blendingEnabled = YES;
        c.sourceRGBBlendFactor = MTLBlendFactorOneMinusDestinationColor;
        c.destinationRGBBlendFactor = MTLBlendFactorOne;
        c.sourceAlphaBlendFactor = MTLBlendFactorOneMinusDestinationAlpha;
        c.destinationAlphaBlendFactor = MTLBlendFactorOne;
        NSError* error = nil;
        shaftPass = [device newRenderPipelineStateWithDescriptor:pd error:&error];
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
        id<MTLFunction> gm = fn("rabbids/basic", "GM_vs_Main"), gmSkinned = fn("rabbids/basic", "GM_vs_Main_Skinning");
        for (u32 b = 0; b < 3; b++)
            for (u32 t = 0; t < 8; t++) {
                decalPipelines[b][t] = makeDecalPipeline(gm, vd, b, t);
                decalPipelinesSkinned[b][t] = makeDecalPipeline(gmSkinned, skinnedVertexDescriptor, b, t);
            }
    }

    setupTextureProjection();

    MTLDepthStencilDescriptor* dd = [MTLDepthStencilDescriptor new];
    dd.depthCompareFunction = MTLCompareFunctionLess;
    dd.depthWriteEnabled = YES;
    depthWrite = [device newDepthStencilStateWithDescriptor:dd];
    dd.depthWriteEnabled = NO;
    dd.depthCompareFunction = MTLCompareFunctionAlways;
    depthAlways = [device newDepthStencilStateWithDescriptor:dd];
    dd.depthCompareFunction = MTLCompareFunctionLessEqual;
    depthDecal = [device newDepthStencilStateWithDescriptor:dd];
    dd.depthWriteEnabled = YES;
    depthLessEqualWrite = [device newDepthStencilStateWithDescriptor:dd];
    dd.depthWriteEnabled = NO;
    dd.depthCompareFunction = MTLCompareFunctionAlways;
    depthOff = [device newDepthStencilStateWithDescriptor:dd];
    dd.depthWriteEnabled = YES;

    depthAlwaysWrite = [device newDepthStencilStateWithDescriptor:dd];
    {
        // The G-buffer's draws (the list's begin 0x4BCD00, depth-stencil states 2 and 3 of 0x4ABA00's
        // table, 0x519050 / 0x519080): ALWAYS, the reference written where the depth test passes
        // (REPLACE; KEEP otherwise), every bit read and written. The original draws a depth
        // prepass first (renderer +0x2F38, 0x4CA930: state 2 everywhere) and the G-buffer with
        // LESSEQUAL and no depth writes, so a pixel keeps its nearest surface's reference, as here.
        MTLDepthStencilDescriptor* gd = [MTLDepthStencilDescriptor new];
        gd.depthCompareFunction = MTLCompareFunctionLess;
        gd.depthWriteEnabled = YES;
        MTLStencilDescriptor* st = [MTLStencilDescriptor new];
        st.stencilCompareFunction = MTLCompareFunctionAlways;
        st.stencilFailureOperation = MTLStencilOperationKeep;
        st.depthFailureOperation = MTLStencilOperationKeep;
        st.depthStencilPassOperation = MTLStencilOperationReplace;
        st.readMask = 0xFF;
        st.writeMask = 0xFF;
        gd.frontFaceStencil = st;
        gd.backFaceStencil = st;
        gbufferStencil = [device newDepthStencilStateWithDescriptor:gd];

        // A draw record whose mask lacks 0x4000 takes the pass's state 0 (compare ALWAYS, no depth
        // writes: the depth-stencil table of 0x4ABA00, mode 0) with the same stencil
        gd.depthCompareFunction = MTLCompareFunctionAlways;
        gd.depthWriteEnabled = NO;
        gbufferStencilNoDepth = [device newDepthStencilStateWithDescriptor:gd];
    }

    MTLSamplerDescriptor* sd = [MTLSamplerDescriptor new];
    sd.minFilter = MTLSamplerMinMagFilterLinear;
    sd.magFilter = MTLSamplerMinMagFilterLinear;
    sd.mipFilter = MTLSamplerMipFilterLinear;
    sd.sAddressMode = MTLSamplerAddressModeRepeat;
    sd.tAddressMode = MTLSamplerAddressModeRepeat;
    sd.maxAnisotropy = 8;
    sampler = [device newSamplerStateWithDescriptor:sd];

    MTLSamplerDescriptor* ss = [MTLSamplerDescriptor new];
    ss.minFilter = MTLSamplerMinMagFilterLinear;
    ss.magFilter = MTLSamplerMinMagFilterLinear;
    ss.sAddressMode = MTLSamplerAddressModeClampToEdge;
    ss.tAddressMode = MTLSamplerAddressModeClampToEdge;
    ss.compareFunction = MTLCompareFunctionLessEqual;
    shadowSampler = [device newSamplerStateWithDescriptor:ss];

    // The post noise sampler (view+0x1428, 0x4823C0): point filtering, wrap.
    MTLSamplerDescriptor* ps = [MTLSamplerDescriptor new];
    ps.minFilter = MTLSamplerMinMagFilterNearest;
    ps.magFilter = MTLSamplerMinMagFilterNearest;
    ps.sAddressMode = MTLSamplerAddressModeRepeat;
    ps.tAddressMode = MTLSamplerAddressModeRepeat;
    pointWrapSampler = [device newSamplerStateWithDescriptor:ps];

    MTLSamplerDescriptor* cs = [MTLSamplerDescriptor new];
    cs.minFilter = MTLSamplerMinMagFilterLinear;
    cs.magFilter = MTLSamplerMinMagFilterLinear;
    cs.sAddressMode = MTLSamplerAddressModeClampToEdge;
    cs.tAddressMode = MTLSamplerAddressModeClampToEdge;
    clampSampler = [device newSamplerStateWithDescriptor:cs];

    // State 5 (bilinear, wrap): the bloom and DOF results in the main pass.
    MTLSamplerDescriptor* lw = [MTLSamplerDescriptor new];
    lw.minFilter = MTLSamplerMinMagFilterLinear;
    lw.magFilter = MTLSamplerMinMagFilterLinear;
    lw.sAddressMode = MTLSamplerAddressModeRepeat;
    lw.tAddressMode = MTLSamplerAddressModeRepeat;
    linearWrapSampler = [device newSamplerStateWithDescriptor:lw];

    MTLTextureDescriptor* wd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                  width:1
                                                                                 height:1
                                                                              mipmapped:NO];

    white = [device newTextureWithDescriptor:wd];
    const u32 px = 0xFFFFFFFF;
    [white replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&px bytesPerRow:4];
    fallbackMaterial.diffuse = white;

    MTLTextureDescriptor* cd = [MTLTextureDescriptor textureCubeDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                     size:1
                                                                                mipmapped:NO];

    blackCube = [device newTextureWithDescriptor:cd];
    const u32 black = 0xFF000000;
    for (int f = 0; f < 6; f++) {
        [blackCube replaceRegion:MTLRegionMake2D(0, 0, 1, 1)
                     mipmapLevel:0
                           slice:f
                       withBytes:&black
                     bytesPerRow:4
                   bytesPerImage:4];
    }

    shadowMaps = makeShadowMaps(1);
    makeNoiseTexture();
    GpuLight none{};
    lightBuffer = [device newBufferWithBytes:&none length:sizeof(none) options:MTLResourceStorageModeShared];
}

id<MTLTexture> Renderer::Impl::makeTarget(MTLPixelFormat format, u32 w, u32 h) {
    MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format
                                                                                 width:w
                                                                                height:h
                                                                             mipmapped:NO];

    d.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    d.storageMode = MTLStorageModePrivate;
    return [device newTextureWithDescriptor:d];
}

void Renderer::Impl::ensureTargets(u32 w, u32 h) {
    if (w == targetWidth && h == targetHeight) return;
    albedoRT = makeTarget(kAlbedoFormat, w, h);
    normalRT = makeTarget(kNormalFormat, w, h);
    precompRT = makeTarget(kPrecompFormat, w, h);
    lightParamsRT = makeTarget(kLightParamsFormat, w, h);
    depthRT = makeTarget(MTLPixelFormat(kDepthFormat), w, h);
    stencilRT = makeTarget(kStencilFormat, w, h);
    hdrRT = makeTarget(kHdrFormat, w, h);
    copyRT = makeTarget(kHdrFormat, w, h);
    smogRT = makeTarget(MTLPixelFormatRGBA16Float, w, h);
    shaftRT = makeTarget(MTLPixelFormatRGB10A2Unorm, std::max(w / 4, 1u), std::max(h / 4, 1u));
    shaftTempRT = makeTarget(MTLPixelFormatRGBA8Unorm, std::max(w / 4, 1u), std::max(h / 4, 1u));
    sceneDepthRT = makeTarget(MTLPixelFormat(kDepthFormat), w, h);

    sceneRT = makeTarget(kHdrFormat, w, h);
    aaRT = makeTarget(kHdrFormat, w, h);
    postRT = makeTarget(kHdrFormat, w, h);
    const u32 hw = std::max(w / 2, 1u), hh = std::max(h / 2, 1u);
    halfRT = makeTarget(kPackedFormat, hw, hh);
    dofRT = makeTarget(kLdrFormat, hw, hh);
    dofTempRT = makeTarget(kLdrFormat, hw, hh);
    bloomWidth = std::max(hw / 2, 1u);
    bloomHeight = std::max(hh / 2, 1u);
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
namespace {

// ZD_NO_STATE_CACHE=1: every set goes through (to compare a frame with and without the cache)
bool disabled() {
    static const bool off = Gear::switchGet("ZD_NO_STATE_CACHE") != nullptr;
    return off;
}

}  // namespace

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
