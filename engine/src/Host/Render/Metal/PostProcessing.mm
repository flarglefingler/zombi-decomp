// PostProcessing (source): the view's post chain, from the lit scene to the output, and the objects that restrict
// some of its effects to the pixels they cover.
//   The post chain (encodePost): tone mapping, AA, the half and quarter size downscale, remanence, zoom blur, DOF,
//   bloom, refraction and postprocess_main.fx, then chromatic aberration; its noise texture; the cinematics' border.
//   K3D_material_PostProcessMask (setupPostProcessMask, encodePostProcessMask): the mask texture the main pass reads.
// Was: postprocess.mm, post_process_mask.mm. Specified by docs/formats/postprocess.md (PostProcessMask) and
// docs/formats/material.md (PostProcessMask); the sources of the numbers are the addresses in the comments below.

#include "Render/Metal/RendererImpl.h"

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"
#include "Gear/Math/Random.h"

namespace Host::Render {

namespace {

// The noise texture (0x51FD50): 32x32 texels, each channel drawn modulo 0xFF
constexpr u32 kNoiseTextureSize = 32;
constexpr u32 kNoiseValueModulus = 0xFF;
constexpr u32 kBytesPerPixel = 4;

// The views the post chain keeps per-view buffers for (remanence's accumulation and previous scene): 0..3
// (written u32(kLastViewIndex) in std::min: the reference to the constant would change the compiled code)
constexpr u32 kLastViewIndex = 3;

// A [0, 1] factor quantised as 0x4AC880 does: x 255.5 + 0.5, the low byte, over 255
constexpr f32 kByteQuantiseScale = 255.5f;
constexpr f32 kByteQuantiseRound = 0.5f;
constexpr int kLowByteMask = 0xFF;
constexpr f32 kByteRange = 255.0f;

// The settings' effect bits (PostProcessSettings::effects, post+0x2F8)
constexpr u32 kEffectColourRemap = 0x10;         // the colour remap and desaturation (COLOREMAP_USE_MASK)
constexpr u32 kEffectAntiAliasing = 0x2;         // the AA pass (0x4B8830, 0x4B9120)
constexpr u32 kEffectRefraction = 0x8;           // refraction, slot 3 (0x51F0A0)
constexpr u32 kEffectRemanence = 0x40;           // remanence, slot 6 (0x5202E0)
constexpr u32 kEffectBoxBlur = 0x200;            // the box blur
constexpr u32 kEffectFullscreenColour = 0x8000;  // the fullscreen colour (FULLSCREENCOLOR_USE_MASK)

// The settings' refraction flags (+0x16C): bit 2 is REFRACTION_MASK
constexpr u32 kRefractionMaskFlag = 2;

// The fullscreen colour's flags (+0x2E4): bit 2 "ignores the mask"
constexpr u32 kFullscreenIgnoresMask = 2;

// The zoom blur's third value is per cent, then times 1.5 [I: the 1.5 is not traced]
constexpr f32 kZoomBlurPercent = 0.01f;
constexpr f32 kZoomBlurTapScale = 1.5f;

// DOF's f4_LogBlurParams: the blur's fixed UV units (width, height), and the four taps at +/-0.25 of it
constexpr f32 kDofBlurWidthTexels = 640.0f;
constexpr f32 kDofBlurHeightTexels = 240.0f;
constexpr f32 kDofBlurTapOffset = 0.25f;

// The bloom's blur: eight log-blur passes, four directions at 6 texels, then the same four reversed at a third of
// the length (0x4BAC30)
constexpr int kBloomDirectionCount = 4;
constexpr int kBloomPassCount = 8;
constexpr f32 kBloomReversedScale = -0.33f;  // the second four passes' direction scale

// The four directions' weights are the settings' bloom weight times 0.5, 2 x 1/3, 3 x 1/4 and 12 x 1/15
constexpr f32 kBloomWeightThird = 0.33333334f;
constexpr f32 kBloomWeightQuarter = 0.25f;
constexpr f32 kBloomWeightFifteenth = 0.06666667f;
constexpr f32 kBloomLateAlphaWeight = 0.5f;  // the first four passes' alpha weight factor (the last four: 1)

// The main pass's texture slots (postprocess_main.fx's samplers)
constexpr NSUInteger kMainSceneSlot = 0;
constexpr NSUInteger kMainNoiseSlot = 1;
constexpr NSUInteger kMainVignettingSlot = 2;  // samp_Vignetting
constexpr NSUInteger kMainBloomSlot = 3;
constexpr NSUInteger kMainLensSlot = 4;
constexpr NSUInteger kMainDepthSlot = 5;
constexpr NSUInteger kMainDofSlot = 6;
constexpr NSUInteger kMainPerturbationSlot = 7;
constexpr NSUInteger kMainVignettingPreviousSlot = 8;  // samp_VignettingPrevious
constexpr NSUInteger kMainZoomBlurSlot = 9;
constexpr NSUInteger kMainMaskSlot = 10;  // samp_Mask
constexpr NSUInteger kMainRemanenceSlot = 11;

// The cinematics' border (0x4B9C20): bars at most 50 per cent of the height, in per cent
constexpr f32 kBorderMaxPercent = 50.0f;
constexpr f32 kPercentToFraction = 0.01f;

// The effect mask's defaults under this count leave the mask out unless an object writes 1 (0x4B9D40)
constexpr f32 kMaskDefaultLeastRead = 0.01f;

// The channel bits of view80+8: each visible mask layer's refresh sets or clears the pair of bits for its x, y, z
constexpr u32 kMaskRedIsOne = 0x1;      // x: R = 1
constexpr u32 kMaskRedIsZero = 0x2;     // x: R = 0
constexpr u32 kMaskGreenIsOne = 0x4;    // y: G = 1
constexpr u32 kMaskGreenIsZero = 0x8;   // y: G = 0
constexpr u32 kMaskBlueIsOne = 0x10;    // z: B = 1
constexpr u32 kMaskBlueIsZero = 0x20;   // z: B = 0
constexpr u32 kMaskBlueIsBlend = 0x40;  // z: the blend of +0x17C = 4

// The mask draw's pipeline variants: the colour-write masks by channel, and the destination-colour blend after them
constexpr u32 kMaskDestColourBlendVariant = 16;

// 0x4B8950's clear: v x 255 + 0.5 clamped to [0, 255]
constexpr f32 kMaskClearScale = 255.0f;
constexpr f32 kMaskClearRound = 0.5f;

}  // namespace

// The post chain: downscale, DOF, bloom and postprocess_main.fx, and its noise texture.
// The noise texture (0x51FD50): 32x32, from the engine's shared generator (DAT_00D91CC0) where it
// stands, not reseeded. Its initial 42 has already gone into the random table (0xB75A30, at
// start), so the texture starts at the 2,049th draw at the earliest. 0x51FF60 makes it the
// first time the noise effect needs it, so in the game any draws in between (particles,
// scripts) move it on too; the engine has no other user of the generator yet.
void Renderer::Impl::makeNoiseTexture() {
    std::vector<u32> pixels(kNoiseTextureSize * kNoiseTextureSize);
    Gear::Rand17& generator = Gear::rand17();
    auto next = [&generator]() { return generator.step() % kNoiseValueModulus; };

    for (u32& pixel : pixels) {
        const u32 alpha = next();
        const u32 drawB = next();
        const u32 drawC = next();
        const u32 drawD = next();

        // A8R8G8B8: a, d & a, a & c, a & b
        pixel = (alpha << 24) | ((drawD & alpha) << 16) | ((alpha & drawC) << 8) | (alpha & drawB);
    }

    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
                                                                                          width:kNoiseTextureSize
                                                                                         height:kNoiseTextureSize
                                                                                      mipmapped:NO];

    noiseTexture = [device newTextureWithDescriptor:descriptor];
    [noiseTexture replaceRegion:MTLRegionMake2D(0, 0, kNoiseTextureSize, kNoiseTextureSize)
                    mipmapLevel:0
                      withBytes:pixels.data()
                    bytesPerRow:kNoiseTextureSize * kBytesPerPixel];
}

// 0x4BAC30: the scene downscaled by 4, the brightpass, then 8 log-blur passes: four
// directions at 6 texels, then the same four reversed at a third of the length.
template <typename QuadPass>
// Slot 17 (0x51C090): the scene downscaled to half size, then to quarter size, with
// tech_Downscale2x2 (a bilinear tap: a 2x2 box), packed like the RGB10A2 scene buffer.
void Renderer::Impl::encodeDownscale(QuadPass& quadPass, id<MTLTexture> source) {
    BloomPassUniforms passUniforms{};
    passUniforms.params[0] = 1.0f / kMaxRgb10a2Range;
    quadPass(halfRT, downscale, source, &passUniforms, nil, "post: downscale 1/2");
    passUniforms.params[0] = 1.0f;
    quadPass(bloomRT[0], downscale, halfRT, &passUniforms, nil, "post: downscale 1/4");
}

// Slot 6, remanence (0x5202E0), after the downscaler's half-size scene (halfRT) is made. The effect's accumulation
// buffer for the view is made the first time ("mpo_AccumulationBuffer", half size, A8R8G8B8, kept), and drawn opaque
// with alpha 0 then; every other time PS_RemanenceCopy is blended into it (blend state 0x18) by the blend factor, which
// is the elapsed time since the effect's first draw, up to the settings' cap (+0x194: `remanenceTime`, +0x4C), quantised
// as 0x4AC880 does (x 255.5 + 0.5, the low byte: a factor of 1 or more wraps to 0). The inputs are this frame's half-size
// scene and the last frame's (the downscaler's other buffer: kept only when the last run had the effect, 0x51C460, 0x51C510),
// this frame's again when there is none.
void Renderer::Impl::encodeRemanence(id<MTLCommandBuffer> commandBuffer, FrameUniforms& frameUniforms,
                                     const ViewSettings& viewSettings, bool prevKept) {
    const u32 view = std::min(viewIndex, u32(kLastViewIndex));
    __strong id<MTLTexture>& accum = remanenceAccum[view];
    bool created = false;

    if (!accum || accum.width != halfRT.width || accum.height != halfRT.height) {
        accum = makeTarget(kLdrFormat, halfRT.width, halfRT.height);
        remanenceTime = 0;
        created = true;
    }

    remanenceTime = std::min(remanenceTime + frameDt, viewSettings.remanenceCap);
    BloomPassUniforms passUniforms{};

    // f4_RemanenceParams: (+0x198 x3, +0x190 x +0x198)
    passUniforms.params[0] = passUniforms.params[1] = passUniforms.params[2] = viewSettings.remanenceScale;
    passUniforms.params[3] = created ? 0.0f : viewSettings.remanenceWeight * viewSettings.remanenceScale;
    id<MTLTexture> previous = prevKept && remanencePrev[view] ? remanencePrev[view] : halfRT;

    MTLRenderPassDescriptor* descriptor = [MTLRenderPassDescriptor renderPassDescriptor];
    descriptor.colorAttachments[0].texture = accum;
    descriptor.colorAttachments[0].loadAction = created ? MTLLoadActionDontCare : MTLLoadActionLoad;
    descriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, descriptor, "post: remanence");
    [encoder setRenderPipelineState:created ? remanenceFirst : remanenceBlend];
    if (!created) {
        const f32 scaled = remanenceTime * kByteQuantiseScale;
        const f32 byte =
            f32(int(scaled <= 0.0f ? scaled - kByteQuantiseRound : scaled + kByteQuantiseRound) & kLowByteMask) /
            kByteRange;

        [encoder setBlendColorRed:byte green:byte blue:byte alpha:byte];
    }

    [encoder setFragmentBytes:&passUniforms length:sizeof(passUniforms) atIndex:2];
    [encoder setFragmentTexture:halfRT atIndex:0];
    [encoder setFragmentTexture:previous atIndex:1];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
    frameUniforms.postExtra[1] = 1.0f;
}

// DOF (slot 2, 0x51CDA0) at half size: FirstPass (blur amount from view depth into alpha),
// BorderPass (spreads near blur), one BlurPass.
template <typename QuadPass>
void Renderer::Impl::encodeDof(QuadPass& quadPass, const ViewSettings& viewSettings) {
    const ViewSettings::Dof& dof = viewSettings.dof;
    const f32 halfWidth = f32(halfRT.width);
    BloomPassUniforms passUniforms{};

    // f4_DOFParams: near = saturate((d - F8) / (F8 - F4)), far = saturate((d - F104) / (F104 - F100))
    const f32 nearRange = dof.nearRamp[1] - dof.nearRamp[0];
    const f32 farRange = dof.farRamp[1] - dof.farRamp[0];
    passUniforms.params[0] = 1.0f / nearRange;
    passUniforms.params[1] = -dof.nearRamp[1] / nearRange;
    passUniforms.params[2] = 1.0f / farRange;
    passUniforms.params[3] = -dof.farRamp[1] / farRange;
    quadPass(dofRT, dofFirst, halfRT, &passUniforms, postDepth, "post: DOF");

    // f4_DOFBorderParams = (F10C/W, F10C/W, -F10C/2W, -F10C/2W), taps at +/-xw and +/-zy
    passUniforms = {};
    passUniforms.params[0] = dof.border / halfWidth;
    passUniforms.params[1] = -0.5f * dof.border / halfWidth;
    passUniforms.params[2] = -0.5f * dof.border / halfWidth;
    passUniforms.params[3] = dof.border / halfWidth;
    quadPass(dofTempRT, dofBorder, dofRT, &passUniforms, nil, "post: DOF");

    // f4_LogBlurParams = (-F108/640, -F108/240), four taps at +/-0.25 of it (fixed UV units)
    passUniforms = {};
    passUniforms.params[0] = kDofBlurTapOffset * -dof.blurSpread / kDofBlurWidthTexels;
    passUniforms.params[1] = kDofBlurTapOffset * -dof.blurSpread / kDofBlurHeightTexels;
    quadPass(dofRT, dofBlur, dofTempRT, &passUniforms, nil, "post: DOF");
}

template <typename QuadPass, typename AfterBrightpass>
void Renderer::Impl::encodeBloom(QuadPass& quadPass, const ViewSettings& viewSettings,
                                 AfterBrightpass&& afterBrightpass) {
    const ViewSettings::BloomExtra& bloomExtra = viewSettings.bloomExtra;
    const f32 texelWidth = 1.0f / f32(bloomWidth);
    const f32 texelHeight = 1.0f / f32(bloomHeight);
    BloomPassUniforms passUniforms{};

    passUniforms.params[0] = texelWidth;
    passUniforms.params[1] = texelHeight;

    // Feedback (+0x14) blends the brightpass into last frame's bloom with BLENDFACTOR +0x5C,
    // but the target is cleared first, so on PC it only scales the brightpass (not on the
    // first frame it's on).
    passUniforms.params[2] = 1.0f;
    if (bloomExtra.feedback && bloomFeedbackPrev) {
        const f32 quantised =
            f32(int(bloomExtra.feedbackFactor * kByteQuantiseScale + kByteQuantiseRound) & kLowByteMask);
        passUniforms.params[2] = quantised / kByteRange;
    }

    bloomFeedbackPrev = bloomExtra.feedback;
    std::copy(viewSettings.bloomThreshold, viewSettings.bloomThreshold + 4, passUniforms.threshold);
    quadPass(bloomRT[1], bloomBrightpass, bloomRT[0], &passUniforms, nil, "post: bloom");
    afterBrightpass(bloomRT[1]);  // 0x4BAC30 "Bloom #2 (after brightpass copy)": the LDR bloom batch buffer is added

    const f32 weight = viewSettings.bloomWeight;
    const f32 alphaWeight = viewSettings.bloomAlphaWeight;
    const f32 radius = bloomExtra.radius;
    f32 aspectX = viewSettings.bloomAspect;  // +0x58 over 1 shortens y instead
    f32 aspectY = 1.0f;

    if (aspectX > 1.0f) {
        aspectY = 1.0f / aspectX;
        aspectX = 1.0f;
    }

    // (the name `dirs` stays: another name for this table moves the unwind blocks of encodePost)
    const f32 dirs[kBloomDirectionCount][2] = {{-1.0f, -1.5f}, {-1.5f, 1.0f}, {1.5f, -1.0f}, {1.0f, 1.5f}};
    const f32 weights[kBloomDirectionCount] = {weight * 0.5f, weight * 2.0f * kBloomWeightThird,
                                               weight * 3.0f * kBloomWeightQuarter,
                                               weight * 12.0f * kBloomWeightFifteenth};
    int source = 1;

    for (int i = 0; i < kBloomPassCount; i++) {
        const int direction = i % kBloomDirectionCount;
        const f32 scale = i < kBloomDirectionCount ? 1.0f : kBloomReversedScale;
        passUniforms = {};
        passUniforms.params[0] = dirs[direction][0] * texelWidth * radius * aspectX * scale;
        passUniforms.params[1] = dirs[direction][1] * texelHeight * radius * aspectY * scale;
        passUniforms.params[2] = weights[direction];
        passUniforms.params[3] =
            weights[direction] * alphaWeight * (i < kBloomDirectionCount ? kBloomLateAlphaWeight : 1.0f);
        const int destination = source == 1 ? 2 : 1;
        quadPass(bloomRT[destination], bloomBlur, bloomRT[source], &passUniforms, nil, "post: bloom");
        source = destination;
    }

    bloomResult = source;
}

// The post chain, from the lit scene (hdrRT) to the output.
// Kept whole (about 190 lines): it encodes the passes one after the other on one command buffer, each step needs the
// previous ones' locals (the source texture, the effect switches, the mask), and the steps are members of the private
// Renderer::Impl with templated lambdas inlined into it, so a cut would change the compiled code.
void Renderer::Impl::encodePost(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output,
                                const Camera& camera, u32 width, u32 height, const ViewSettings& viewSettings,
                                FrameUniforms& frameUniforms, const Gear::Mat4& viewProjection,
                                const SceneRefraction& refraction, FrameStats& stats) {
    // Tone mapping into the post chain's source
    auto quadPass = [&](id<MTLTexture> target, id<MTLRenderPipelineState> pipeline, id<MTLTexture> source,
                        const BloomPassUniforms* uniforms, id<MTLTexture> secondSource, const char* label) {
        MTLRenderPassDescriptor* descriptor = [MTLRenderPassDescriptor renderPassDescriptor];
        descriptor.colorAttachments[0].texture = target;
        descriptor.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        descriptor.colorAttachments[0].storeAction = MTLStoreActionStore;
        id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, descriptor, label);
        [encoder setRenderPipelineState:pipeline];
        [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
        if (uniforms) [encoder setFragmentBytes:uniforms length:sizeof(*uniforms) atIndex:2];
        [encoder setFragmentTexture:source atIndex:0];
        if (secondSource) [encoder setFragmentTexture:secondSource atIndex:1];
        [encoder setFragmentSamplerState:clampSampler atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    };

    // The mask texture first (0x4B8BE0 calls 0x4B8950 before the chain's passes: it reads the scene's depth, which the
    // refraction and bloom draws below leave alone); the main pass reads it as samp_Mask when an effect uses it
    const bool hasMask =
        encodePostProcessMask(commandBuffer, frameUniforms, Frustum(viewProjection), viewSettings, width, height);
    quadPass(sceneRT, scenePass, hdrRT, nullptr, nil, "post: scene");

    // The post chain runs up to three passes (0x4B8830, 0x4B9120): AA, then everything
    // else, then chromatic aberration. Each reads the previous pass's output.
    id<MTLTexture> source = sceneRT;
    if (viewSettings.effects & kEffectAntiAliasing) {
        quadPass(aaRT, aaPass, sceneRT, nullptr, nil, "post: AA");
        source = aaRT;
    }

    // Slot 17's downscale runs when bloom, DOF, the zoom blur or remanence needs it (effect flag 0x20000). The remanence
    // test always passes (0x521BE0), so the settings' bit is the effect's switch.
    const bool remanenceOn = (viewSettings.effects & kEffectRemanence) != 0 && !debug.noRemanence;
    const bool downscaled =
        frameUniforms.bloom[0] > 0 || frameUniforms.dof[0] > 0 || frameUniforms.zoomBlur[0] > 0 || remanenceOn;

    if (downscaled) encodeDownscale(quadPass, source);

    // The downscaler's ping-pong (0x51C090, 0x51C460): the half-size scene is kept for the next frame while the effect is
    // on, and given up by a run without it. `remanenceKept` is its +0x78 at the start of the run.
    const bool prevKept = remanenceKept && remanencePrev[std::min(viewIndex, u32(kLastViewIndex))] != nil;
    if (remanenceOn) encodeRemanence(commandBuffer, frameUniforms, viewSettings, prevKept);
    if (downscaled) {
        const u32 view = std::min(viewIndex, u32(kLastViewIndex));
        if (remanenceOn) {
            __strong id<MTLTexture>& kept = remanencePrev[view];
            if (!kept || kept.width != halfRT.width || kept.height != halfRT.height)
                kept = makeTarget(kPackedFormat, halfRT.width, halfRT.height);
            id<MTLBlitCommandEncoder> blit = [commandBuffer blitCommandEncoder];
            [blit copyFromTexture:halfRT toTexture:kept];
            [blit endEncoding];
        } else {
            remanencePrev[view] = nil;
        }

        remanenceKept = remanenceOn;
    }

    if (frameUniforms.zoomBlur[0] > 0) {
        // Slot 8, 0x51E9B0: quarter-size packed source, six taps, opacity capped at 1.
        BloomPassUniforms passUniforms{};
        passUniforms.params[0] = viewSettings.zoomBlur[0];
        passUniforms.params[1] = viewSettings.zoomBlur[1];
        passUniforms.params[2] = viewSettings.zoomBlur[2] * kZoomBlurPercent * kZoomBlurTapScale;
        passUniforms.params[3] = std::min(viewSettings.zoomBlur[3], 1.0f);
        quadPass(zoomBlurRT, zoomBlurPass, bloomRT[0], &passUniforms, nil, "post: zoom blur");
    }

    if (frameUniforms.dof[0] > 0) encodeDof(quadPass, viewSettings);
    if (frameUniforms.bloom[0] > 0) {
        // The LDR bloom list (K3D_material_LDRBloom layers, pass bit 0x100000) is drawn into the batch buffer first
        // (0x4BAC30: only with bloom on and a visible item), then added to the brightpass result
        const bool ldrBatch = encodeLdrBloomBatch(commandBuffer, frameUniforms, Frustum(viewProjection), viewSettings);
        encodeBloom(quadPass, viewSettings, [&](id<MTLTexture> brightpass) {
            if (ldrBatch) encodeLdrBloomComposite(commandBuffer, brightpass);
        });

        // Lens flares are drawn by the bloom effect (0x4BAC30), so only when bloom runs.
        if (encodeLensFlares(commandBuffer, frameUniforms, viewProjection, camera, width, height))
            frameUniforms.bloom[1] = 1;
    } else {
        bloomFeedbackPrev = false;
    }

    // Refraction (slot 3, pass 1: 0x51F0A0): the perturbation texture, when the settings switch
    // the effect on and a refraction draw is in view
    if ((viewSettings.effects & kEffectRefraction) && !debug.noRefraction &&
        encodeRefraction(commandBuffer, frameUniforms, Frustum(viewProjection), refraction.meshes, refraction.particles,
                         refraction.particleVertices, stats)) {
        frameUniforms.refraction[0] = 1;
        frameUniforms.refraction[1] =
            (viewSettings.refractionFlags & kRefractionMaskFlag) ? 1.0f : 0.0f;  // REFRACTION_MASK
    }

    // Chromatic aberration is its own last pass (0x522120) unless nothing else runs.
    const bool mainEffects = frameUniforms.zoomBlur[0] > 0 || frameUniforms.bloom[0] > 0 || frameUniforms.dof[0] > 0 ||
                             frameUniforms.post[3] > 0 || frameUniforms.post[0] != 1.0f ||
                             frameUniforms.post[1] != 0.0f || frameUniforms.vignette[3] > 0 ||
                             frameUniforms.fullscreen[3] > 0 || frameUniforms.refraction[0] > 0 ||
                             frameUniforms.postExtra[1] > 0;
    const bool chromaticPassOn = frameUniforms.chromatic[3] > 0 && mainEffects;

    if (chromaticPassOn) frameUniforms.chromatic[2] = 1.0f;

    // postprocess_main.fx
    MTLRenderPassDescriptor* mainPass = output;
    if (chromaticPassOn) {
        mainPass = [MTLRenderPassDescriptor renderPassDescriptor];
        mainPass.colorAttachments[0].texture = postRT;
        mainPass.colorAttachments[0].loadAction = MTLLoadActionDontCare;
        mainPass.colorAttachments[0].storeAction = MTLStoreActionStore;
    }

    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, mainPass, "post: main");
    [encoder setRenderPipelineState:chromaticPassOn ? postPassHdr : postPass];
    [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
    [encoder setFragmentTexture:source atIndex:kMainSceneSlot];
    [encoder setFragmentTexture:noiseTexture atIndex:kMainNoiseSlot];

    // 0x521DF0: the new texture is samp_Vignetting, or the old one when the new one is gone; the old one is
    // samp_VignettingPrevious with both
    [encoder setFragmentTexture:viewSettings.vignette      ? viewSettings.vignette
                                : viewSettings.vignetteOld ? viewSettings.vignetteOld
                                                           : white
                        atIndex:kMainVignettingSlot];
    [encoder setFragmentTexture:viewSettings.vignetteOld ? viewSettings.vignetteOld : white
                        atIndex:kMainVignettingPreviousSlot];
    [encoder setFragmentTexture:bloomRT[bloomResult] atIndex:kMainBloomSlot];
    [encoder setFragmentTexture:lensRT atIndex:kMainLensSlot];
    [encoder setFragmentTexture:postDepth atIndex:kMainDepthSlot];
    [encoder setFragmentTexture:dofRT atIndex:kMainDofSlot];
    [encoder setFragmentTexture:perturbationRT atIndex:kMainPerturbationSlot];
    [encoder setFragmentTexture:zoomBlurRT atIndex:kMainZoomBlurSlot];
    [encoder setFragmentTexture:hasMask ? postProcessMaskRT : white atIndex:kMainMaskSlot];
    [encoder setFragmentTexture:remanenceOn ? remanenceAccum[std::min(viewIndex, u32(kLastViewIndex))] : white
                        atIndex:kMainRemanenceSlot];
    [encoder setFragmentSamplerState:pointWrapSampler atIndex:0];

    [encoder setFragmentSamplerState:clampSampler atIndex:1];
    [encoder setFragmentSamplerState:linearWrapSampler atIndex:2];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
    if (chromaticPassOn) {
        encoder = beginPass(commandBuffer, output, "post: chromatic aberration");
        [encoder setRenderPipelineState:chromaticPass];
        [encoder setFragmentBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
        [encoder setFragmentTexture:postRT atIndex:0];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        [encoder endEncoding];
    }
}

// 0x47FD00 -> 0x4B8F70 -> 0x4B9C20: after the view's post chain (or its full-screen video), before
// its FIRe players: with the border's switch (settings +0x748 bit 0) and a size, two bars of the
// settings' colour, each min(size, 50) per cent of the height, at the top and the bottom
// (0x4C30F0's rectangles (0, 0, 1, f) and (0, 1 - f, 1, 1)). The cinematics' black bars:
// CINE_FX_BackBorder.rdp, which rabbids::ActivatorEvent applies (0x1014DA20).
void Renderer::Impl::encodeBorder(id<MTLCommandBuffer> commandBuffer, MTLRenderPassDescriptor* output, u32 width,
                                  u32 height, u32 safeTop, u32 safeHeight) {
    if (!(tvBorder.enabled & 1) || !width || !height) return;
    const f32 fraction = std::min(tvBorder.size, kBorderMaxPercent) * kPercentToFraction;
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
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, pass, "view: border");
    [encoder setRenderPipelineState:borderPass];
    [encoder setFragmentBytes:tvBorder.rgba length:sizeof(tvBorder.rgba) atIndex:0];
    // Fill: the bars are the safe area's and reach out to the window's sides, the bands above and below the safe
    // area are the bars' colour too, so the cinematic's border covers the picture the whole way [I]
    const double safeSpan = safeHeight ? double(safeHeight) : double(height);
    const double bar = safeSpan * double(fraction);
    const double topBar = double(safeTop) + bar;
    const double bottomStart = double(safeTop) + safeSpan - bar;
    const double starts[2] = {0.0, bottomStart};
    const double sizes[2] = {topBar, safeHeight ? double(height) - bottomStart : bar};
    for (u32 index = 0; index < 2; ++index) {
        const double top = starts[index];
        [encoder setViewport:MTLViewport{0.0, top, double(width), sizes[index], 0.0, 1.0}];
        [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    }

    [encoder endEncoding];
}

// K3D_material_PostProcessMask: objects that restrict the post chain's colour remap, box blur and fullscreen
// colour to the pixels they cover (the scanner's pickups stand out of its black overlay). The post chain
// (0x4B8BE0) draws the view's PostProcessMask list (view80+0x12E4, pass bit 0x80000: the layers' pass mask, which
// their constructor 0x4F3BC0 sets and 0x4F4280 keeps while the layer's enable +0x180 is set) into a texture,
// "PostProcessMaskTex" (0x4B8950), before its passes; the main pass (0x4B9120) reads it as samp_Mask, its r for
// the colour remap and the desaturation (COLOREMAP_USE_MASK), g for the box blur, b for the fullscreen colour
// (FULLSCREENCOLOR_USE_MASK). docs/formats/postprocess.md (PostProcessMask), material.md (PostProcessMask).
// The draw setup's texture (0x4F3C20): the layer's mask +0xD8 when +0x1C8 is set, which the loader never does, else
// the default texture (DAT_00D93CA0 + 0x5C, white), whose alpha clip passes everywhere. The channel constants and
// the colour-write choice are k3d::MaterialLayer::maskDraw's.
void Renderer::Impl::setupPostProcessMask(GpuMaterial& gpuMaterial, const LyN::K3D::MaterialLayer& layer,
                                          LyN::K3D::Assets& assets) {
    auto material = std::make_shared<PostProcessMaskMaterial>();
    material->texture = white;
    if (!layer.slotParams.empty() && layer.slotParams[0].enabled && !layer.textureSlots.empty() &&
        layer.textureSlots[0])
        if (id<MTLTexture> maskTexture = texture(layer.textureSlots[0], assets)) material->texture = maskTexture;

    // The layer is in the list only while it is active and enabled (postProcessMaskLayers, visual_items.mm), so the
    // draw is set up with both (0x4F3C20's +0x17C = 1 case reads them)
    material->classData = layer.postProcessMask;
    material->classData.enabled = 1;
    material->draw = LyN::K3D::MaterialLayer::maskDraw(material->classData, true);
    gpuMaterial.postProcessMask = std::move(material);
}

// 0x4B8950, with the tests 0x4B9D40 makes of what the mask would do. Returns whether the mask texture was made;
// `fu.mask` then says which effects read it and whether the fullscreen colour is left out.
//
// The pass runs when the effect mask (post+0x2F8) has the colour remap (0x10), the box blur (0x200) or the fullscreen
// colour (0x8000), the view's mask list is not empty (view80+0x12EC: the visible items) and 0x4B9D40 finds an
// effect to restrict (post+0x3D4 not 0). 0x4B9D40's inputs are the effects' mask defaults (the remap's +0x128, the
// box blur's +0x1E8, the fullscreen colour's +0x2EC, with its flag +0x2E4 bit 2 "ignores the mask") and which
// channels the objects write, view80+8: each mask layer's refresh (vt+0x1C, 0x4F42A0) sets or clears the pair of
// bits for its x (1: R = 1, 2: R = 0), y (4, 8: G) and, while active, z (0x10: B = 1, 0x20: B = 0, 0x40: the blend
// of +0x17C = 4). An effect reads the mask when its default isn't 0 or an object writes its channel with 1
// (the default 0 and no object writing 1 leave nothing of it: it is left out) and some object writes the channel:
//   remap 0x10: (default >= 0.01 or bit 1) and (bits 1 | 2), else left out;
//   box blur 0x200: (default >= 0.01 or bit 4) and (bits 4 | 8), else left out;
//   fullscreen colour 0x8000, unless its flags ignore the mask: left out when the default is under 0.01 and no
//   object writes 1 (bit 0x10), else reads the mask when any of 0x70 is set.
// The refresh runs when a layer's draws are asked for, which the engine has no hook for: the bits are the visible mask
// layers' refreshes in list order, kept from frame to frame like the view's word [I, deviations.md T353].
//
// The texture is the scene's size (depth bound for the test: view+0xA5AC), cleared to R = the remap default, G =
// the box blur default, B = the fullscreen default (each x 255 + 0.5, rounded) and A = 0 (0x5A0460), then the list is
// drawn with the pass class 0xC6C274's begin 0x4CB060: depth state 1 (LESSEQUAL, no writes), blend state 0, each
// layer's own blend state (the colour-write mask by the channels it writes).
// Kept whole (about 130 lines): the tests, the clear and the draw loop share the locals of the effects' switches.
bool Renderer::Impl::encodePostProcessMask(id<MTLCommandBuffer> commandBuffer, FrameUniforms& frameUniforms,
                                           const Frustum& frustum, const ViewSettings& viewSettings, u32 width,
                                           u32 height) {
    if (!(viewSettings.effects & (kEffectFullscreenColour | kEffectBoxBlur | kEffectColourRemap))) return false;

    std::vector<const DrawItem*> items;
    for (const std::vector<DrawItem>* list : {&postProcessMaskItems, &itemPostProcessMask})
        for (const DrawItem& item : *list)
            if (visible(frustum, item)) items.push_back(&item);
    if (items.empty()) return false;

    for (const DrawItem* item : items)
        postProcessMaskBits = LyN::K3D::MaterialLayer::maskViewBits(item->material->postProcessMask->classData,
                                                                    postProcessMaskBits, true);
    const u32 bits = postProcessMaskBits;  // (| post+0x3D0, which the chain clears after each run)

    u32 effectsReadingMask = 0;
    u32 effectsLeftOut = 0;
    if (viewSettings.effects &
        kEffectBoxBlur) {  // the box blur (not drawn here: no shipped settings have it; the tests are the same)
        if (viewSettings.boxBlurMaskDefault >= kMaskDefaultLeastRead || (bits & kMaskGreenIsOne)) {
            if (bits & (kMaskGreenIsOne | kMaskGreenIsZero)) effectsReadingMask = kEffectBoxBlur;
        } else {
            effectsLeftOut = kEffectBoxBlur;
        }
    }

    if (viewSettings.effects & kEffectColourRemap) {
        if (viewSettings.remapMaskDefault >= kMaskDefaultLeastRead || (bits & kMaskRedIsOne)) {
            if (bits & (kMaskRedIsOne | kMaskRedIsZero)) effectsReadingMask |= kEffectColourRemap;
        } else {
            effectsLeftOut |= kEffectColourRemap;
        }
    }

    if ((viewSettings.effects & kEffectFullscreenColour) && !(viewSettings.fullscreenFlags & kFullscreenIgnoresMask)) {
        if (viewSettings.fullscreenMaskDefault < kMaskDefaultLeastRead && !(bits & kMaskBlueIsOne)) {
            effectsLeftOut |= kEffectFullscreenColour;
        } else if (bits & (kMaskBlueIsOne | kMaskBlueIsZero | kMaskBlueIsBlend)) {
            effectsReadingMask |= kEffectFullscreenColour;
        }
    }

    if (Gear::traceOn(Gear::Channel::ViewSettings))
        Gear::traceWrite(
            Gear::Channel::ViewSettings,
            "post-process mask: %zu items, view bits %02X, defaults remap %.2f box blur %.2f fullscreen %.2f (flags %u), "
            "effects read it %04X, left out %04X\n",
            items.size(), bits, viewSettings.remapMaskDefault, viewSettings.boxBlurMaskDefault,
            viewSettings.fullscreenMaskDefault, viewSettings.fullscreenFlags, effectsReadingMask, effectsLeftOut);
    if (effectsReadingMask == 0) return false;

    const u32 maskWidth = u32(depthRT.width);
    const u32 maskHeight = u32(depthRT.height);
    (void)width, (void)height;
    if (!postProcessMaskRT || postProcessMaskRT.width != maskWidth || postProcessMaskRT.height != maskHeight)
        postProcessMaskRT = makeTarget(kLdrFormat, maskWidth, maskHeight);

    // The clear (0x4B8950): v x 255 + 0.5 clamped to [0, 255] and rounded to even (x87), alpha 0
    auto channel = [](f32 value) {
        f32 scaled = value * kMaskClearScale + kMaskClearRound;
        if (scaled < 0.0f) scaled = 0.0f;
        if (kMaskClearScale - scaled < 0.0f) scaled = kMaskClearScale;
        return f64(std::nearbyint(scaled)) / 255.0;
    };

    MTLRenderPassDescriptor* renderPass = [MTLRenderPassDescriptor renderPassDescriptor];
    renderPass.colorAttachments[0].texture = postProcessMaskRT;
    renderPass.colorAttachments[0].loadAction = MTLLoadActionClear;
    renderPass.colorAttachments[0].clearColor =
        MTLClearColorMake(channel(viewSettings.remapMaskDefault), channel(viewSettings.boxBlurMaskDefault),
                          channel(viewSettings.fullscreenMaskDefault), 0);
    renderPass.colorAttachments[0].storeAction = MTLStoreActionStore;
    renderPass.depthAttachment.texture = depthRT;
    renderPass.depthAttachment.loadAction = MTLLoadActionLoad;
    renderPass.depthAttachment.storeAction = MTLStoreActionStore;
    FrameStats stats;
    id<MTLRenderCommandEncoder> encoder = beginPass(commandBuffer, renderPass, "post: PostProcessMask");
    [encoder setDepthStencilState:depthDecal];  // LESSEQUAL, no writes (depth state 1)
    [encoder setVertexBytes:&frameUniforms length:sizeof(frameUniforms) atIndex:1];
    [encoder setFragmentSamplerState:sampler atIndex:0];

    for (const DrawItem* item : items) {
        const PostProcessMaskMaterial& material = *item->material->postProcessMask;
        PostProcessMaskUniforms uniforms{};
        std::copy(std::begin(item->uniforms.model), std::end(item->uniforms.model), uniforms.model);
        worldViewProj(item->uniforms.model, uniforms.modelViewProj);
        std::copy(std::begin(material.draw.params), std::end(material.draw.params), uniforms.params);
        [encoder setRenderPipelineState:postProcessMaskDraw[item->palette ? 1 : 0][material.draw.destColorBlend
                                                                                       ? kMaskDestColourBlendVariant
                                                                                       : material.draw.writeBits]];
        [encoder setVertexBytes:&uniforms length:sizeof(uniforms) atIndex:2];
        [encoder setFragmentTexture:material.texture atIndex:0];
        if (item->palette) {
            [encoder setVertexBuffer:item->mesh->blend offset:0 atIndex:kSkinBlendSlot];
            [encoder setVertexBuffer:item->palette offset:0 atIndex:kSkinPaletteSlot];
        }

        if (item->maxZ < 1.0f)
            [encoder setViewport:(MTLViewport){0, 0, double(maskWidth), double(maskHeight), 0, double(item->maxZ)}];
        drawIndexed(encoder, *item, stats);
        if (item->maxZ < 1.0f) [encoder setViewport:(MTLViewport){0, 0, double(maskWidth), double(maskHeight), 0, 1}];
    }

    [encoder endEncoding];

    frameUniforms.mask[0] = (effectsReadingMask & kEffectColourRemap) ? 1.0f : 0.0f;
    frameUniforms.mask[1] = (effectsReadingMask & kEffectBoxBlur) ? 1.0f : 0.0f;
    frameUniforms.mask[2] = (effectsReadingMask & kEffectFullscreenColour) ? 1.0f : 0.0f;

    // The fullscreen colour left out: its keys cleared from the pass (0x4B9120, slot 15's +0x28). The remap left out
    // clears slot 9's keys instead of its own (known-bugs.md #6): the remap still runs, unmasked
    frameUniforms.mask[3] = (effectsLeftOut & kEffectFullscreenColour) ? 1.0f : 0.0f;
    return true;
}

}  // namespace Host::Render
