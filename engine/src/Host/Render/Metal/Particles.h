#pragma once

// The GPU sprites' constant block (Particles.mm).

#import <Metal/Metal.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "Gear/Types.h"
#include "Render/Metal/GpuTypes.h"
#include "K3D/Textures.h"
#include "K3D/Scene.h"
#include "Particles/ParticleSystem.h"

namespace Host::Render {
namespace detail {

// Must match GpuSpriteUniforms in shaders/material/GPUSprite.metal (Render/Metal/Particles.mm)
struct GpuSpriteUniforms {
    f32 viewProj[16];
    f32 fades[4], extrusionDir1Anim[4], extrusionDir2[4], accelPosRot[4], subSprScale[4], extCoefOp[4];
    f32 globalColor[4], cosSeries[4], sinSeries[4], animConst[4], scaleSpeed[4], fadeInOut[4];
    f32 params[2][4];
    f32 color[4];
    f32 extraParam[4];
    u32 features[4];
};

}  // namespace detail
}  // namespace Host::Render
