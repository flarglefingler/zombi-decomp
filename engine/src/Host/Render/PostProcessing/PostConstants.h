#pragma once

// The post chain's pass constants (BloomPassUniforms, the block of the remanence, DOF and bloom passes): what a view's
// settings make of them, as functions of their inputs. Plain C++: the Metal half (Render/Metal/PostProcessing.mm) only
// uploads them.
// Was: the constants packed inline in Renderer::Impl::encodeRemanence, encodeDof and encodeBloom.
// Specified by docs/formats/postprocess.md (Bloom, Depth of field, Remanence).

#include "Gear/Types.h"
#include "Render/PostProcessing/PostProcessing.h"
#include "Render/ViewSettings/ViewSettings.h"

namespace Host::Render {

// A [0, 1] factor quantised as 0x4AC880 does: x 255.5 + 0.5, the low byte, over 255
constexpr f32 kByteQuantiseScale = 255.5f;
constexpr f32 kByteQuantiseRound = 0.5f;
constexpr int kLowByteMask = 0xFF;
constexpr f32 kByteRange = 255.0f;

// The bloom's blur: eight log-blur passes, four directions at 6 texels, then the same four reversed at a third of
// the length (0x4BAC30)
constexpr int kBloomDirectionCount = 4;
constexpr int kBloomPassCount = 8;

// f4_RemanenceParams: (+0x198 x3, +0x190 x +0x198); the first draw (`created`) takes no weight of the last frame
detail::BloomPassUniforms remanencePassUniforms(const detail::ViewSettings& viewSettings, bool created);

// DOF at half size (slot 2, 0x51CDA0): the first pass's ramps, the border pass's taps and the blur pass's taps
detail::BloomPassUniforms dofFirstPassUniforms(const detail::ViewSettings::Dof& dof);
detail::BloomPassUniforms dofBorderPassUniforms(const detail::ViewSettings::Dof& dof, f32 halfWidth);
detail::BloomPassUniforms dofBlurPassUniforms(const detail::ViewSettings::Dof& dof);

// The bloom's brightpass: the texel of the bloom target, the feedback's scale (a feedback pass blends in last frame's
// bloom only when `feedbackPrev`) and the settings' thresholds
detail::BloomPassUniforms bloomBrightpassUniforms(const detail::ViewSettings& viewSettings, u32 bloomWidth,
                                                  u32 bloomHeight, bool feedbackPrev);

// One of the bloom's kBloomPassCount blur passes (0 to 7)
detail::BloomPassUniforms bloomBlurPassUniforms(const detail::ViewSettings& viewSettings, u32 bloomWidth,
                                                u32 bloomHeight, int pass);

}  // namespace Host::Render
