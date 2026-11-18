#pragma once

// The texture projectors' constant block (Projectors.mm).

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

// shaders/material/ProjectorMaterial.metal ProjUniforms
struct ProjUniforms {
    f32 model[16];
    f32 modelViewProj[16];
    f32 worldToTexture[12][4];
    f32 projDirection[4][4];
    f32 uvMat[2][4];
    f32 distFade12[4];
    f32 distFade34[4];
    f32 globalFade[4];
    f32 thresholdSelfIllum[4];
    f32 diffuseColor[4];
    f32 specParam[4];
    f32 viewI[3][4];
    f32 sh[4][4];
    u32 features[4];
    u32 lights[12];
    u32 lightCounts[4];
};

}  // namespace detail
}  // namespace Host::Render
