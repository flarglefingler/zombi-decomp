#pragma once

// The screen-space AO's constant block (AoUniforms, it must match lighting/ambientOcclusion.hlsl) and what its passes
// put in it: the target sizes, the projection and view rows, the PC exe's constants (0xC6F080..0xC6F0B0), the 32-offset
// sample pattern (0x51B320) and the blur shifts of each pass. Plain C++: Render/Metal/AmbientOcclusionBloom.mm only
// uploads the block and draws.
// Was: the first half of Renderer::Impl::encodeAmbientOcclusion and its anonymous namespace.
// Specified by docs/formats/postprocess.md (the AO).

#include "Gear/Math/Math.h"
#include "Gear/Types.h"

namespace Host::Render {

// Matches the layout in lighting/ambientOcclusion.hlsl. The source's jitter branch is dead;
// its 32 offsets are made once by 0x51B320 from the game's random table.
struct AoUniforms {
    f32 projection[4];
    f32 viewRows[3][4];
    f32 offsetFactor[4];
    f32 parameters[4];
    f32 blur[4];
    f32 sampleOffset[16][4];
};

constexpr int kAoHalfSampleCount = 16;  // the taps of one draw (the pattern has two draws' worth)

// The blur shifts of the passes, in quarter-size pixels (the first blur's is set by buildAoUniforms)
constexpr f32 kAoEdgeShiftPixels = 1.0f;  // the quarter edge draw's shift
constexpr f32 kAoResolveShiftPixels = 0.75f;  // the full-size resolve's narrower blur

// The AO's quarter-size render targets (0x51A6B0): each dimension rounds up to a multiple of 16
struct AoQuarterSize {
    u32 width;
    u32 height;
};

AoQuarterSize aoQuarterSize(u32 width, u32 height);

// The block for a view of `width` x `height` pixels with the vertical field of view `fovY`: its projection terms, the
// view's rotation rows, the constants and the first blur's shift
AoUniforms buildAoUniforms(f32 fovY, const Gear::Mat4& view, u32 width, u32 height, AoQuarterSize quarter);

// c4..c19: the half of the sample pattern the next draw takes (`first` is 0 or kAoHalfSampleCount; memcpy from
// 0xD94E48 / 0xD94F48)
void aoSetSampleOffsets(AoUniforms& ao, int first);

// The blur's pixel shift (zw): `pixels` over the quarter-size target
void aoSetBlurShift(AoUniforms& ao, f32 pixels, AoQuarterSize quarter);

}  // namespace Host::Render
