// The post chain's pass constants (PostConstants.h). Moved without a change of arithmetic out of
// Renderer::Impl::encodeRemanence, encodeDof and encodeBloom (Render/Metal/PostProcessing.mm).

#include "Render/PostProcessing/PostConstants.h"

#include <algorithm>

namespace Host::Render {

using namespace detail;

namespace {

// DOF's f4_LogBlurParams: the blur's fixed UV units (width, height), and the four taps at +/-0.25 of it
constexpr f32 kDofBlurWidthTexels = 640.0f;
constexpr f32 kDofBlurHeightTexels = 240.0f;
constexpr f32 kDofBlurTapOffset = 0.25f;

constexpr f32 kBloomReversedScale = -0.33f;  // the second four passes' direction scale

// The four directions' weights are the settings' bloom weight times 0.5, 2 x 1/3, 3 x 1/4 and 12 x 1/15
constexpr f32 kBloomWeightThird = 0.33333334f;
constexpr f32 kBloomWeightQuarter = 0.25f;
constexpr f32 kBloomWeightFifteenth = 0.06666667f;
constexpr f32 kBloomLateAlphaWeight = 0.5f;  // the first four passes' alpha weight factor (the last four: 1)

}  // namespace

BloomPassUniforms remanencePassUniforms(const ViewSettings& viewSettings, bool created) {
    BloomPassUniforms passUniforms{};

    // f4_RemanenceParams: (+0x198 x3, +0x190 x +0x198)
    passUniforms.params[0] = passUniforms.params[1] = passUniforms.params[2] = viewSettings.remanenceScale;
    passUniforms.params[3] = created ? 0.0f : viewSettings.remanenceWeight * viewSettings.remanenceScale;

    return passUniforms;
}

BloomPassUniforms dofFirstPassUniforms(const ViewSettings::Dof& dof) {
    BloomPassUniforms passUniforms{};

    // f4_DOFParams: near = saturate((d - F8) / (F8 - F4)), far = saturate((d - F104) / (F104 - F100))
    const f32 nearRange = dof.nearRamp[1] - dof.nearRamp[0];
    const f32 farRange = dof.farRamp[1] - dof.farRamp[0];
    passUniforms.params[0] = 1.0f / nearRange;
    passUniforms.params[1] = -dof.nearRamp[1] / nearRange;
    passUniforms.params[2] = 1.0f / farRange;
    passUniforms.params[3] = -dof.farRamp[1] / farRange;

    return passUniforms;
}

BloomPassUniforms dofBorderPassUniforms(const ViewSettings::Dof& dof, f32 halfWidth) {
    BloomPassUniforms passUniforms{};

    // f4_DOFBorderParams = (F10C/W, F10C/W, -F10C/2W, -F10C/2W), taps at +/-xw and +/-zy
    passUniforms.params[0] = dof.border / halfWidth;
    passUniforms.params[1] = -0.5f * dof.border / halfWidth;
    passUniforms.params[2] = -0.5f * dof.border / halfWidth;
    passUniforms.params[3] = dof.border / halfWidth;

    return passUniforms;
}

BloomPassUniforms dofBlurPassUniforms(const ViewSettings::Dof& dof) {
    BloomPassUniforms passUniforms{};

    // f4_LogBlurParams = (-F108/640, -F108/240), four taps at +/-0.25 of it (fixed UV units)
    passUniforms.params[0] = kDofBlurTapOffset * -dof.blurSpread / kDofBlurWidthTexels;
    passUniforms.params[1] = kDofBlurTapOffset * -dof.blurSpread / kDofBlurHeightTexels;

    return passUniforms;
}

BloomPassUniforms bloomBrightpassUniforms(const ViewSettings& viewSettings, u32 bloomWidth, u32 bloomHeight,
                                          bool feedbackPrev) {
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
    if (bloomExtra.feedback && feedbackPrev) {
        const f32 quantised =
            f32(int(bloomExtra.feedbackFactor * kByteQuantiseScale + kByteQuantiseRound) & kLowByteMask);
        passUniforms.params[2] = quantised / kByteRange;
    }

    std::copy(viewSettings.bloomThreshold, viewSettings.bloomThreshold + 4, passUniforms.threshold);

    return passUniforms;
}

BloomPassUniforms bloomBlurPassUniforms(const ViewSettings& viewSettings, u32 bloomWidth, u32 bloomHeight, int pass) {
    const ViewSettings::BloomExtra& bloomExtra = viewSettings.bloomExtra;
    const f32 texelWidth = 1.0f / f32(bloomWidth);
    const f32 texelHeight = 1.0f / f32(bloomHeight);
    const f32 weight = viewSettings.bloomWeight;
    const f32 alphaWeight = viewSettings.bloomAlphaWeight;
    const f32 radius = bloomExtra.radius;
    f32 aspectX = viewSettings.bloomAspect;  // +0x58 over 1 shortens y instead
    f32 aspectY = 1.0f;

    if (aspectX > 1.0f) {
        aspectY = 1.0f / aspectX;
        aspectX = 1.0f;
    }

    const f32 directions[kBloomDirectionCount][2] = {{-1.0f, -1.5f}, {-1.5f, 1.0f}, {1.5f, -1.0f}, {1.0f, 1.5f}};
    const f32 weights[kBloomDirectionCount] = {weight * 0.5f, weight * 2.0f * kBloomWeightThird,
                                               weight * 3.0f * kBloomWeightQuarter,
                                               weight * 12.0f * kBloomWeightFifteenth};
    const int direction = pass % kBloomDirectionCount;
    const f32 scale = pass < kBloomDirectionCount ? 1.0f : kBloomReversedScale;
    BloomPassUniforms passUniforms{};
    passUniforms.params[0] = directions[direction][0] * texelWidth * radius * aspectX * scale;
    passUniforms.params[1] = directions[direction][1] * texelHeight * radius * aspectY * scale;
    passUniforms.params[2] = weights[direction];
    passUniforms.params[3] =
        weights[direction] * alphaWeight * (pass < kBloomDirectionCount ? kBloomLateAlphaWeight : 1.0f);

    return passUniforms;
}

}  // namespace Host::Render
