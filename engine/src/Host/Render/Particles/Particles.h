#pragma once

// The GPU sprites' constant block, used by Particles.mm to draw the GPU sprite particles. It must match
// GpuSpriteUniforms in shaders/material/GPUSprite.hlsl byte for byte (the struct's field order is the layout the
// shader reads).

#include "Gear/Types.h"

namespace Host::Render {
namespace detail {

// A particle quad: four vertices drawn as two triangles (six indices)
constexpr int kVerticesPerQuad = 4;
constexpr int kIndicesPerQuad = 6;

// Must match GpuSpriteUniforms in shaders/material/GPUSprite.hlsl (Render/Metal/Particles.mm)
struct GpuSpriteUniforms {
    f32 viewProj[16];
    f32 fades[4];
    f32 extrusionDir1Anim[4];
    f32 extrusionDir2[4];
    f32 accelPosRot[4];
    f32 subSprScale[4];
    f32 extCoefOp[4];
    f32 globalColor[4];
    f32 cosSeries[4];
    f32 sinSeries[4];
    f32 animConst[4];
    f32 scaleSpeed[4];
    f32 fadeInOut[4];
    f32 params[2][4];
    f32 color[4];
    f32 extraParam[4];
    u32 features[4];
};

}  // namespace detail
}  // namespace Host::Render
