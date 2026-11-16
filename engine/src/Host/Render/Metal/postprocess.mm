// The post chain: downscale, DOF, bloom and postprocess_main.fx, and its noise texture.
#include "Render/Metal/renderer_impl.h"

#include "Gear/Math/Random.h"

namespace Host::Render {

// The noise texture (0x51FD50): 32x32, from the engine's shared generator (DAT_00D91CC0) where it
// stands, not reseeded. Its initial 42 has already gone into the random table (0xB75A30, at
// start), so the texture starts at the 2,049th draw at the earliest. 0x51FF60 makes it the
// first time the noise effect needs it, so in the game any draws in between (particles,
// scripts) move it on too; the engine has no other user of the generator yet.
void Renderer::Impl::makeNoiseTexture() {
    std::vector<u32> px(32 * 32);
    Gear::Rand17& rnd = Gear::rand17();
    auto next = [&rnd]() { return rnd.step() % 0xFF; };

    for (u32& p : px) {
        u32 a = next(), b = next(), c = next(), d = next();

        // A8R8G8B8: a, d & a, a & c, a & b
        p = (a << 24) | ((d & a) << 16) | ((a & c) << 8) | (a & b);
    }

    MTLTextureDescriptor* d = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                 width:32
                                                                                height:32
                                                                             mipmapped:NO];

    noiseTexture = [device newTextureWithDescriptor:d];
    [noiseTexture replaceRegion:MTLRegionMake2D(0, 0, 32, 32) mipmapLevel:0 withBytes:px.data() bytesPerRow:32 * 4];
}

// 0x4BAC30: the scene downscaled by 4, the brightpass, then 8 log-blur passes: four
// directions at 6 texels, then the same four reversed at a third of the length.
template <typename QuadPass>
// Slot 17 (0x51C090): the scene downscaled to half size, then to quarter size, with
// tech_Downscale2x2 (a bilinear tap: a 2x2 box), packed like the RGB10A2 scene buffer.
void Renderer::Impl::encodeDownscale(QuadPass& quadPass, id<MTLTexture> source) {
    BloomPassUniforms p{};
    p.params[0] = 1.0f / kMaxRgb10a2Range;
    quadPass(halfRT, downscale, source, &p, nil, "post: downscale 1/2");
    p.params[0] = 1.0f;
    quadPass(bloomRT[0], downscale, halfRT, &p, nil, "post: downscale 1/4");
}

// Slot 6, remanence (0x5202E0), after the downscaler's half-size scene (halfRT) is made. The effect's accumulation
// buffer for the view is made the first time ("mpo_AccumulationBuffer", half size, A8R8G8B8, kept), and drawn opaque
// with alpha 0 then; every other time PS_RemanenceCopy is blended into it (blend state 0x18) by the blend factor, which
// is the elapsed time since the effect's first draw, up to the settings' cap (+0x194: `remanenceTime`, +0x4C), quantised
// as 0x4AC880 does (x 255.5 + 0.5, the low byte: a factor of 1 or more wraps to 0). The inputs are this frame's half-size
// scene and the last frame's (the downscaler's other buffer: kept only when the last run had the effect, 0x51C460, 0x51C510),
// this frame's again when there is none.
void Renderer::Impl::encodeRemanence(id<MTLCommandBuffer> cb, FrameUniforms& fu, const ViewSettings& vs,
                                     bool prevKept) {
    const u32 view = std::min(viewIndex, 3u);
    __strong id<MTLTexture>& accum = remanenceAccum[view];
    bool created = false;

    if (!accum || accum.width != halfRT.width || accum.height != halfRT.height) {
        accum = makeTarget(kLdrFormat, halfRT.width, halfRT.height);
        remanenceTime = 0;
        created = true;
    }

    remanenceTime = std::min(remanenceTime + frameDt, vs.remanenceCap);
    BloomPassUniforms p{};
    p.params[0] = p.params[1] = p.params[2] = vs.remanenceScale;  // f4_RemanenceParams: (+0x198 x3, +0x190 x +0x198)
    p.params[3] = created ? 0.0f : vs.remanenceWeight * vs.remanenceScale;
    id<MTLTexture> previous = prevKept && remanencePrev[view] ? remanencePrev[view] : halfRT;
    MTLRenderPassDescriptor* d = [MTLRenderPassDescriptor renderPassDescriptor];
    d.colorAttachments[0].texture = accum;
    d.colorAttachments[0].loadAction = created ? MTLLoadActionDontCare : MTLLoadActionLoad;
    d.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> e = beginPass(cb, d, "post: remanence");
    [e setRenderPipelineState:created ? remanenceFirst : remanenceBlend];
    if (!created) {
        const f32 scaled = remanenceTime * 255.5f;
        const f32 byte = f32(int(scaled <= 0.0f ? scaled - 0.5f : scaled + 0.5f) & 0xFF) / 255.0f;
        [e setBlendColorRed:byte green:byte blue:byte alpha:byte];
    }

    [e setFragmentBytes:&p length:sizeof(p) atIndex:2];
    [e setFragmentTexture:halfRT atIndex:0];
    [e setFragmentTexture:previous atIndex:1];
    [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [e endEncoding];
    fu.postExtra[1] = 1.0f;
}

// DOF (slot 2, 0x51CDA0) at half size: FirstPass (blur amount from view depth into alpha),
// BorderPass (spreads near blur), one BlurPass.
template <typename QuadPass>
void Renderer::Impl::encodeDof(QuadPass& quadPass, const ViewSettings& vs) {
    const ViewSettings::Dof& d = vs.dof;
    const f32 hw = f32(halfRT.width);
    BloomPassUniforms p{};

    // f4_DOFParams: near = saturate((d - F8) / (F8 - F4)), far = saturate((d - F104) / (F104 - F100))
    const f32 nearD = d.nearRamp[1] - d.nearRamp[0], farD = d.farRamp[1] - d.farRamp[0];
    p.params[0] = 1.0f / nearD;
    p.params[1] = -d.nearRamp[1] / nearD;
    p.params[2] = 1.0f / farD;
    p.params[3] = -d.farRamp[1] / farD;
    quadPass(dofRT, dofFirst, halfRT, &p, postDepth, "post: DOF");

    // f4_DOFBorderParams = (F10C/W, F10C/W, -F10C/2W, -F10C/2W), taps at +/-xw and +/-zy
    p = {};
    p.params[0] = d.border / hw;
    p.params[1] = -0.5f * d.border / hw;
    p.params[2] = -0.5f * d.border / hw;
    p.params[3] = d.border / hw;
    quadPass(dofTempRT, dofBorder, dofRT, &p, nil, "post: DOF");

    // f4_LogBlurParams = (-F108/640, -F108/240), four taps at +/-0.25 of it (fixed UV units)
    p = {};
    p.params[0] = 0.25f * -d.blurSpread / 640.0f;
    p.params[1] = 0.25f * -d.blurSpread / 240.0f;
    quadPass(dofRT, dofBlur, dofTempRT, &p, nil, "post: DOF");
}

template <typename QuadPass, typename AfterBrightpass>
void Renderer::Impl::encodeBloom(QuadPass& quadPass, const ViewSettings& vs, AfterBrightpass&& afterBrightpass) {
    const ViewSettings::BloomExtra& be = vs.bloomExtra;
    const f32 dx = 1.0f / f32(bloomWidth), dy = 1.0f / f32(bloomHeight);
    BloomPassUniforms p{};

    p.params[0] = dx;
    p.params[1] = dy;

    // Feedback (+0x14) blends the brightpass into last frame's bloom with BLENDFACTOR +0x5C,
    // but the target is cleared first, so on PC it only scales the brightpass (not on the
    // first frame it's on).
    p.params[2] = 1.0f;
    if (be.feedback && bloomFeedbackPrev) p.params[2] = f32(int(be.feedbackFactor * 255.5f + 0.5f) & 0xFF) / 255.0f;
    bloomFeedbackPrev = be.feedback;
    std::copy(vs.bloomThreshold, vs.bloomThreshold + 4, p.threshold);
    quadPass(bloomRT[1], bloomBrightpass, bloomRT[0], &p, nil, "post: bloom");
    afterBrightpass(bloomRT[1]);  // 0x4BAC30 "Bloom #2 (after brightpass copy)": the LDR bloom batch buffer is added

    const f32 weight = vs.bloomWeight, alphaWeight = vs.bloomAlphaWeight, r = be.radius;
    f32 ax = vs.bloomAspect, ay = 1.0f;  // +0x58 over 1 shortens y instead
    if (ax > 1.0f) {
        ay = 1.0f / ax;
        ax = 1.0f;
    }

    const f32 dirs[4][2] = {{-1.0f, -1.5f}, {-1.5f, 1.0f}, {1.5f, -1.0f}, {1.0f, 1.5f}};
    const f32 weights[4] = {weight * 0.5f, weight * 2.0f * 0.33333334f, weight * 3.0f * 0.25f,
                            weight * 12.0f * 0.06666667f};
    int src = 1;

    for (int i = 0; i < 8; i++) {
        const int k = i % 4;
        const f32 s = i < 4 ? 1.0f : -0.33f;
        p = {};
        p.params[0] = dirs[k][0] * dx * r * ax * s;
        p.params[1] = dirs[k][1] * dy * r * ay * s;
        p.params[2] = weights[k];
        p.params[3] = weights[k] * alphaWeight * (i < 4 ? 0.5f : 1.0f);
        const int dst = src == 1 ? 2 : 1;
        quadPass(bloomRT[dst], bloomBlur, bloomRT[src], &p, nil, "post: bloom");
        src = dst;
    }

    bloomResult = src;
}

// The post chain, from the lit scene (hdrRT) to the output.
void Renderer::Impl::encodePost(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, const Camera& cam, u32 w,
                                u32 h, const ViewSettings& vs, FrameUniforms& fu, const Gear::Mat4& vp,
                                const SceneRefraction& refraction, FrameStats& stats) {
    // Tone mapping into the post chain's source
    auto quadPass = [&](id<MTLTexture> target, id<MTLRenderPipelineState> pipe, id<MTLTexture> source,
                        const BloomPassUniforms* pass, id<MTLTexture> source2, const char* label) {
        MTLRenderPassDescriptor* d = [MTLRenderPassDescriptor renderPassDescriptor];
        d.colorAttachments[0].texture = target;
        d.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        d.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> e = beginPass(cb, d, label);
        [e setRenderPipelineState:pipe];
        [e setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
        if (pass) [e setFragmentBytes:pass length:sizeof(*pass) atIndex:2];
        [e setFragmentTexture:source atIndex:0];
        if (source2) [e setFragmentTexture:source2 atIndex:1];
        [e setFragmentSamplerState:clampSampler atIndex:0];
        [e drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [e endEncoding];
    };

    // The mask texture first (0x4B8BE0 calls 0x4B8950 before the chain's passes: it reads the scene's depth, which the
    // refraction and bloom draws below leave alone); the main pass reads it as samp_Mask when an effect uses it
    const bool hasMask = encodePostProcessMask(cb, fu, Frustum(vp), vs, w, h);
    quadPass(sceneRT, scenePass, hdrRT, nullptr, nil, "post: scene");

    // The post chain runs up to three passes (0x4B8830, 0x4B9120): AA, then everything
    // else, then chromatic aberration. Each reads the previous pass's output.
    id<MTLTexture> source = sceneRT;
    if (vs.effects & 0x2) {
        quadPass(aaRT, aaPass, sceneRT, nullptr, nil, "post: AA");
        source = aaRT;
    }

    // Slot 17's downscale runs when bloom, DOF, the zoom blur or remanence needs it (effect flag 0x20000). The remanence
    // test always passes (0x521BE0), so the settings' bit is the effect's switch.
    const bool remanenceOn = (vs.effects & 0x40) != 0 && !debug.noRemanence;
    const bool downscaled = fu.bloom[0] > 0 || fu.dof[0] > 0 || fu.zoomBlur[0] > 0 || remanenceOn;
    if (downscaled) encodeDownscale(quadPass, source);

    // The downscaler's ping-pong (0x51C090, 0x51C460): the half-size scene is kept for the next frame while the effect is
    // on, and given up by a run without it. `remanenceKept` is its +0x78 at the start of the run.
    const bool prevKept = remanenceKept && remanencePrev[std::min(viewIndex, 3u)] != nil;
    if (remanenceOn) encodeRemanence(cb, fu, vs, prevKept);
    if (downscaled) {
        const u32 view = std::min(viewIndex, 3u);
        if (remanenceOn) {
            __strong id<MTLTexture>& kept = remanencePrev[view];
            if (!kept || kept.width != halfRT.width || kept.height != halfRT.height)
                kept = makeTarget(kPackedFormat, halfRT.width, halfRT.height);
            id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
            [blit copyFromTexture:halfRT toTexture:kept];
            [blit endEncoding];
        } else {
            remanencePrev[view] = nil;
        }

        remanenceKept = remanenceOn;
    }

    if (fu.zoomBlur[0] > 0) {
        // Slot 8, 0x51E9B0: quarter-size packed source, six taps, opacity capped at 1.
        BloomPassUniforms p{};
        p.params[0] = vs.zoomBlur[0];
        p.params[1] = vs.zoomBlur[1];
        p.params[2] = vs.zoomBlur[2] * 0.01f * 1.5f;
        p.params[3] = std::min(vs.zoomBlur[3], 1.0f);
        quadPass(zoomBlurRT, zoomBlurPass, bloomRT[0], &p, nil, "post: zoom blur");
    }

    if (fu.dof[0] > 0) encodeDof(quadPass, vs);
    if (fu.bloom[0] > 0) {
        // The LDR bloom list (K3D_material_LDRBloom layers, pass bit 0x100000) is drawn into the batch buffer first
        // (0x4BAC30: only with bloom on and a visible item), then added to the brightpass result
        const bool ldrBatch = encodeLdrBloomBatch(cb, fu, Frustum(vp), vs);
        encodeBloom(quadPass, vs, [&](id<MTLTexture> brightpass) {
            if (ldrBatch) encodeLdrBloomComposite(cb, brightpass);
        });

        // Lens flares are drawn by the bloom effect (0x4BAC30), so only when bloom runs.
        if (encodeLensFlares(cb, fu, vp, cam, w, h)) fu.bloom[1] = 1;
    } else {
        bloomFeedbackPrev = false;
    }

    // Refraction (slot 3, pass 1: 0x51F0A0): the perturbation texture, when the settings switch
    // the effect on and a refraction draw is in view
    if ((vs.effects & 0x8) && !debug.noRefraction &&
        encodeRefraction(cb, fu, Frustum(vp), refraction.meshes, refraction.particles, refraction.particleVertices,
                         stats)) {
        fu.refraction[0] = 1;
        fu.refraction[1] = (vs.refractionFlags & 2) ? 1.0f : 0.0f;  // REFRACTION_MASK
    }

    // Chromatic aberration is its own last pass (0x522120) unless nothing else runs.
    const bool mainEffects = fu.zoomBlur[0] > 0 || fu.bloom[0] > 0 || fu.dof[0] > 0 || fu.post[3] > 0 ||
                             fu.post[0] != 1.0f || fu.post[1] != 0.0f || fu.vignette[3] > 0 || fu.fullscreen[3] > 0 ||
                             fu.refraction[0] > 0 || fu.postExtra[1] > 0;
    const bool chromaticPassOn = fu.chromatic[3] > 0 && mainEffects;

    if (chromaticPassOn) fu.chromatic[2] = 1.0f;

    // postprocess_main.fx
    MTLRenderPassDescriptor* mainPass = output;
    if (chromaticPassOn) {
        mainPass = [MTLRenderPassDescriptor renderPassDescriptor];
        mainPass.colorAttachments[0].texture = postRT;
        mainPass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        mainPass.colorAttachments[0].storeAction = MTLStoreActionStore;
    }

    id<MTLRenderCommandEncoder> enc = beginPass(cb, mainPass, "post: main");
    [enc setRenderPipelineState:chromaticPassOn ? postPassHdr : postPass];
    [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
    [enc setFragmentTexture:source atIndex:0];
    [enc setFragmentTexture:noiseTexture atIndex:1];

    // 0x521DF0: the new texture is samp_Vignetting, or the old one when the new one is gone; the old one is
    // samp_VignettingPrevious with both
    [enc setFragmentTexture:vs.vignette ? vs.vignette : vs.vignetteOld ? vs.vignetteOld : white atIndex:2];
    [enc setFragmentTexture:vs.vignetteOld ? vs.vignetteOld : white atIndex:8];
    [enc setFragmentTexture:bloomRT[bloomResult] atIndex:3];
    [enc setFragmentTexture:lensRT atIndex:4];
    [enc setFragmentTexture:postDepth atIndex:5];
    [enc setFragmentTexture:dofRT atIndex:6];
    [enc setFragmentTexture:perturbationRT atIndex:7];
    [enc setFragmentTexture:zoomBlurRT atIndex:9];
    [enc setFragmentTexture:hasMask ? postProcessMaskRT : white atIndex:10];
    [enc setFragmentTexture:remanenceOn ? remanenceAccum[std::min(viewIndex, 3u)] : white atIndex:11];
    [enc setFragmentSamplerState:pointWrapSampler atIndex:0];

    [enc setFragmentSamplerState:clampSampler atIndex:1];
    [enc setFragmentSamplerState:linearWrapSampler atIndex:2];
    [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [enc endEncoding];
    if (chromaticPassOn) {
        enc = beginPass(cb, output, "post: chromatic aberration");
        [enc setRenderPipelineState:chromaticPass];
        [enc setFragmentBytes:&fu length:sizeof(fu) atIndex:1];
        [enc setFragmentTexture:postRT atIndex:0];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [enc endEncoding];
    }
}

// 0x47FD00 -> 0x4B8F70 -> 0x4B9C20: after the view's post chain (or its full-screen video), before
// its FIRe players: with the border's switch (settings +0x748 bit 0) and a size, two bars of the
// settings' colour, each min(size, 50) per cent of the height, at the top and the bottom
// (0x4C30F0's rectangles (0, 0, 1, f) and (0, 1 - f, 1, 1)). The cinematics' black bars:
// CINE_FX_BackBorder.rdp, which rabbids::ActivatorEvent applies (0x1014DA20).
void Renderer::Impl::encodeBorder(id<MTLCommandBuffer> cb, MTLRenderPassDescriptor* output, u32 w, u32 h) {
    if (!(tvBorder.enabled & 1) || !w || !h) return;
    const f32 fraction = std::min(tvBorder.size, 50.0f) * 0.01f;
    if (fraction == 0.0f) return;
    const MTLPixelFormat format = output.colorAttachments[0].texture.pixelFormat;
    if (!borderPass || borderPassFormat != format) {  // the drawable's, or the gamma ramp's target's
        borderPass = makePipeline(fn("core/utils", "vs_Copy"), fn("zd/core/border", "ps_Border"), {format},
                                  MTLPixelFormatInvalid, nil);
        borderPassFormat = format;
    }

    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = output.colorAttachments[0].texture;
    pass.colorAttachments[0].loadAction = MTLLoadActionLoad;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> enc = beginPass(cb, pass, "view: border");
    [enc setRenderPipelineState:borderPass];
    [enc setFragmentBytes:tvBorder.rgba length:sizeof(tvBorder.rgba) atIndex:0];
    const double bar = double(h) * double(fraction);
    for (const double top : {0.0, double(h) - bar}) {
        [enc setViewport:MTLViewport{0.0, top, double(w), bar, 0.0, 1.0}];
        [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }

    [enc endEncoding];
}

}  // namespace Host::Render
