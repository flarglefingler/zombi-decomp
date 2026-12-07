// The frame's constants: FrameUniforms from a view's settings, camera and the debug switches (FrameConstants.h).
// Moved without a change of arithmetic out of Renderer::Impl::encodeScene (Render/Metal/Renderer.mm), where it was the
// first ~190 lines.

#include "Render/Constants/FrameConstants.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace Host::Render {

using namespace detail;

namespace {

// The post-process effect bits of ViewSettings::effects (PostProcessSettings::effects), with the test that reads each
constexpr u32 kEffectBloom = 0x1;  // the bloom test (0x4BC8A0)
constexpr u32 kEffectAntiAliasing = 0x2;  // AA (slot 1), constants 0x51C940 / 0x51CAD0
constexpr u32 kEffectDepthOfField = 0x4;  // the DOF test (0x521BE0) always passes
constexpr u32 kEffectZoomBlur = 0x100;  // 0x51EBA0
constexpr u32 kEffectVignette = 0x4000;  // 0x521F10
constexpr u32 kEffectFullscreenColor = 0x8000;  // test 0x522070, constant 0x521FF0
constexpr u32 kEffectChromaticAberration = 0x10000;  // 0x5221D0, 0x522150

constexpr f32 kByteScale = 255.0f;  // a colour byte over this is a channel; also the bloom weights' least (1 / 255)
constexpr u32 kByteMask = 0xFF;
constexpr int kRemapLutEntries = 16;  // fu.remap, the colour remap's table
constexpr f32 kSmogDensityScale = 0.1f;  // PS_GlobalSmog3D.f4_SmogCurve
constexpr f32 kSmogNearPlaneOffset = 0.01f;  // VS_Smog3D.f4_NearPlane (0x4FD470): 1 cm past the near plane
constexpr f32 kWorldFogDensityScale = 1e-4f;  // 0x4BE4B0
constexpr f32 kWorldFogLeastTransmission = 1e-6f;  // 0x4BE4B0
constexpr f32 kZoomBlurLeast = 0.01f;  // 0x51EBA0: strength and opacity must both exceed this
constexpr f32 kNoiseScaleGain = 0.25f;  // post[1] and post[2]: the settings' noise x 0.25, x -0.125
constexpr f32 kNoiseOffsetGain = -0.125f;
constexpr f32 kFogUnboundedCoefficient = 1e6f;  // [I] the depth fog's ramp when the bloom range is 0: a huge slope
constexpr f32 kChromaticRedStep = 0.01f;  // 0x5221D0: the aberration per cent, the two channels' scales
constexpr f32 kChromaticBlueStep = 0.02f;

// The noise's per-frame transform (0x51FFE0): about one tile per 32 pixels, rescaled between 1.1 and 1.2 times
constexpr f32 kNoiseTilePixels = 32.0f;
constexpr f32 kNoiseScaleLow = 1.1f;
constexpr f32 kNoiseScaleHigh = 1.2f;
constexpr u32 kNoiseHashMultiplier = 2654435761u;  // [I] Knuth's multiplicative hash: this engine's random table
constexpr u32 kNoiseHashShift = 15;
constexpr u32 kNoiseHashMask = 0xFFFF;
constexpr f32 kNoiseHashRange = 65535.0f;

}  // namespace

FrameUniforms buildFrameUniforms(const FrameConstantsInput& input) {
    const ViewSettings& viewSettings = *input.viewSettings;
    const DebugSettings& debug = *input.debug;
    const Gear::Mat4& projection = *input.projection;
    const u32 width = input.width;
    const u32 height = input.height;
    const bool capture = input.capture;

    FrameUniforms frameUniforms{};
    std::copy(std::begin(input.viewProjection->m), std::end(input.viewProjection->m), frameUniforms.viewProj);
    std::copy(input.inverseViewProjection, input.inverseViewProjection + 16, frameUniforms.invViewProj);
    frameUniforms.zBufferParam[0] = projection.at(2, 3);  // GBufferZRead's linear z (fGetLinearZ), from the projection
    frameUniforms.zBufferParam[1] = -projection.at(2, 2);  // the draws were transformed with
    frameUniforms.cameraPos[0] = input.cameraPosition.x;
    frameUniforms.cameraPos[1] = input.cameraPosition.y;
    frameUniforms.cameraPos[2] = input.cameraPosition.z;
    std::copy(viewSettings.ambient, viewSettings.ambient + 3, frameUniforms.ambient);
    std::copy(viewSettings.fillColor, viewSettings.fillColor + 3, frameUniforms.fillColor);
    frameUniforms.viewport[0] = f32(width);
    frameUniforms.viewport[1] = f32(height);
    frameUniforms.viewport[2] = 1.0f / f32(width);
    frameUniforms.viewport[3] = 1.0f / f32(height);
    frameUniforms.exposure[0] = viewSettings.exposure;
    frameUniforms.exposure[1] = kLumWhite;
    frameUniforms.exposure[2] = debug.toneMap ? 0.0f : 1.0f;
    frameUniforms.counts[1] = capture ? 0 : debug.debugView;

    frameUniforms.counts[0] = input.lightCount;
    frameUniforms.debug[0] = debug.sectionCut;
    frameUniforms.time[0] = input.globalTime;
    std::copy(viewSettings.rimColor, viewSettings.rimColor + 3, frameUniforms.rimColor);
    frameUniforms.lighting[0] = viewSettings.lightFactor;
    frameUniforms.lighting[1] = viewSettings.envIntensity;

    // The AO (group 0x8, view +0x2E68 / +0x2E6C, 0x480C60): applied in the lighting pass
    frameUniforms.lighting[2] = viewSettings.ao ? 1.0f : 0.0f;
    frameUniforms.lighting[3] = viewSettings.aoContrast;
    frameUniforms.post[0] = viewSettings.saturation;
    frameUniforms.post[1] = viewSettings.noise * kNoiseScaleGain;
    frameUniforms.post[2] = viewSettings.noise * kNoiseOffsetGain;
    frameUniforms.post[3] = viewSettings.remap ? 1.0f : 0.0f;

    // The vignette runs when the effect's bit is set and a texture is (0x521F10: the new one, +0x2CC, or the old
    // one, +0x2D0). 0x521DF0: with both, the old is samp_VignettingPrevious and ENABLE_VIGNETTING_BLEND blends the
    // two by +0x2D4; with the old alone it is read as the vignette (the new one gone: the group's target has none);
    // the constants are the same
    if ((viewSettings.vignette || viewSettings.vignetteOld) && (viewSettings.effects & kEffectVignette)) {
        f32 rampLow = viewSettings.vignetteCenter - viewSettings.vignetteWidth;
        f32 rampRange = (viewSettings.vignetteWidth + viewSettings.vignetteCenter) - rampLow;
        frameUniforms.vignette[0] = viewSettings.vignetteBlend;
        frameUniforms.vignette[1] = rampRange == 0 ? 0 : 1.0f / rampRange;
        frameUniforms.vignette[2] = rampRange == 0 ? 0 : -(frameUniforms.vignette[1] * rampLow);
        frameUniforms.vignette[3] = viewSettings.vignetteStrength;
        frameUniforms.postExtra[0] =
            viewSettings.vignetteOld && viewSettings.vignette && !debug.noVignetteBlend ? 1.0f : 0.0f;
    }

    for (int i = 0; i < kRemapLutEntries; i++)
        for (int c = 0; c < 3; c++) frameUniforms.remap[i][c] = viewSettings.remapLut[i][c];

    // +0x4 is always on; the mask decides, and the bloom test (0x4BC8A0) needs a blur weight.
    const bool bloomWeights =
        viewSettings.bloomWeight >= 1.0f / kByteScale || viewSettings.bloomAlphaWeight >= 1.0f / kByteScale;
    frameUniforms.bloom[0] = !debug.noBloom && (viewSettings.effects & kEffectBloom) && bloomWeights ? 1.0f : 0.0f;
    const Gear::Vec3 forward = input.cameraForward;
    frameUniforms.cameraForward[0] = forward.x;
    frameUniforms.cameraForward[1] = forward.y;
    frameUniforms.cameraForward[2] = forward.z;
    if (frameUniforms.bloom[0] > 0 && viewSettings.bloomExtra.depthFog) {
        // bloomDepthFogParams (0x4BC6D0): colours per byte / 255; the ramp over the bloom
        // value per channel, the other over view depth.
        const ViewSettings::BloomExtra& bloomExtra = viewSettings.bloomExtra;
        for (int k = 0; k < 3; k++) {
            auto byteOf = [k](u32 colour) { return f32((colour >> (8 * k)) & kByteMask) / kByteScale; };
            const f32 low = byteOf(bloomExtra.fogColorLow);
            const f32 high = byteOf(bloomExtra.fogColorHigh);
            const f32 range = byteOf(bloomExtra.fogBloomRange);

            frameUniforms.fogCoef[k] = range > 0 ? (high - low) / range : kFogUnboundedCoefficient;
            frameUniforms.fogOffset[k] = low;
        }

        const f32 depthRange = bloomExtra.fogDepth[1] - bloomExtra.fogDepth[0];
        frameUniforms.fogCoef[3] = 1.0f / depthRange;
        frameUniforms.fogOffset[3] = -bloomExtra.fogDepth[0] / depthRange;
        frameUniforms.fogParams[0] = bloomExtra.fogSaturation;
        frameUniforms.fogParams[1] = bloomExtra.mergeScale;
        frameUniforms.fogParams[2] = bloomExtra.fogDensity;
        frameUniforms.fogParams[3] = bloomExtra.fogStrength;  // x +0xD8, the cross-fade weight (1 when settled)
        frameUniforms.bloom[2] = 1.0f;
    }

    // 0x51EBA0: strength and opacity must both exceed 0.01.
    frameUniforms.zoomBlur[0] = (viewSettings.effects & kEffectZoomBlur) && viewSettings.zoomBlur[2] > kZoomBlurLeast &&
                                        viewSettings.zoomBlur[3] > kZoomBlurLeast
                                    ? 1.0f
                                    : 0.0f;
    frameUniforms.dof[0] =
        (viewSettings.effects & kEffectDepthOfField) ? 1.0f : 0.0f;  // the DOF test (0x521BE0) always passes
    std::copy(viewSettings.fog.color, viewSettings.fog.color + 3, frameUniforms.worldFog);  // also the smog colour

    // Smog (0x4BE2E0 / 0x4BE060): when the settings allow it and a smog volume is in view
    if (input.smogThisFrame) {
        frameUniforms.smog[0] = viewSettings.fog.smogDensity * kSmogDensityScale;  // PS_GlobalSmog3D.f4_SmogCurve
        frameUniforms.smog[1] = viewSettings.fog.smogPower;
        frameUniforms.smog[2] = 1;
        frameUniforms.smog[3] = debug.smogScale;

        // VS_Smog3D.f4_NearPlane (0x4FD470): the forward axis through a point 1 cm past the near plane
        const Gear::Vec3 axis = input.cameraForward,
                         point = input.cameraPosition + axis * (input.clipNear + kSmogNearPlaneOffset);
        frameUniforms.smogNearPlane[0] = axis.x;
        frameUniforms.smogNearPlane[1] = axis.y;
        frameUniforms.smogNearPlane[2] = axis.z;
        frameUniforms.smogNearPlane[3] = -Gear::dot(axis, point);
    }

    if (viewSettings.fog.on) {  // 0x4BE4B0
        frameUniforms.worldFog[3] =
            std::log2(std::max(1.0f - viewSettings.fog.density * kWorldFogDensityScale, kWorldFogLeastTransmission));
        frameUniforms.worldFogRange[0] = 1.0f - viewSettings.fog.maxFog;
        frameUniforms.worldFogRange[1] = 1.0f;
    }

    if ((viewSettings.effects & kEffectFullscreenColor) &&
        viewSettings.fullscreenColor != 0) {  // test 0x522070, constant 0x521FF0
        for (int k = 0; k < 4; k++)
            frameUniforms.fullscreen[k] = f32((viewSettings.fullscreenColor >> (8 * k)) & kByteMask) / kByteScale;
    }

    if (viewSettings.effects & kEffectAntiAliasing) {  // AA (slot 1), constants 0x51C940 / 0x51CAD0
        const f32 sum = viewSettings.aa.weights[0] + viewSettings.aa.weights[1] + viewSettings.aa.weights[2];
        for (int k = 0; k < 3; k++) frameUniforms.aaWeights[k] = sum != 0 ? viewSettings.aa.weights[k] / sum : 0.0f;
        frameUniforms.aaWeights[3] = viewSettings.aa.threshold;
        frameUniforms.aaParams[0] = viewSettings.aa.step;
        frameUniforms.aaParams[1] = viewSettings.aa.zWeight;
        frameUniforms.aaParams[2] = (viewSettings.aa.flags & 1) ? 1.0f : 0.0f;
    }

    if ((viewSettings.effects & kEffectChromaticAberration) &&
        viewSettings.chromaticAberration > 0.0f) {  // 0x5221D0, 0x522150
        frameUniforms.chromatic[0] = 1.0f - viewSettings.chromaticAberration * kChromaticRedStep;
        frameUniforms.chromatic[1] = 1.0f - viewSettings.chromaticAberration * kChromaticBlueStep;
        frameUniforms.chromatic[3] = 1.0f;
    }

    if (!capture) {
        // 0x51FFE0: the noise tiles about once per 32 pixels, rescaled and moved each
        // frame from a random table (+0x178 / +0x17C taken as 1). The Y scale mixes width
        // and height exactly as the original does.
        auto noiseRandom = [frameIndex = input.frameIndex](u32 k) {
            u32 hash = (frameIndex * 4 + k) * kNoiseHashMultiplier;
            hash ^= hash >> kNoiseHashShift;
            return f32(hash & kNoiseHashMask) / kNoiseHashRange;
        };

        f32 tileColumns = f32(width) / kNoiseTilePixels, tileRows = f32(height) / kNoiseTilePixels;
        frameUniforms.noiseTransform[0] =
            (tileColumns * kNoiseScaleHigh - tileColumns * kNoiseScaleLow) * noiseRandom(0) +
            tileColumns * kNoiseScaleLow;
        frameUniforms.noiseTransform[1] =
            (tileColumns * kNoiseScaleHigh - tileRows * kNoiseScaleLow) * noiseRandom(1) + tileRows * kNoiseScaleLow;
        frameUniforms.noiseTransform[2] = (tileColumns + tileColumns) * noiseRandom(2) - tileColumns;
        frameUniforms.noiseTransform[3] = (tileRows + tileRows) * noiseRandom(3) - tileRows;
    }

    return frameUniforms;
}

}  // namespace Host::Render
