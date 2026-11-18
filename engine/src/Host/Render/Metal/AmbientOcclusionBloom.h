#pragma once

// The LDR bloom's constant block (AmbientOcclusionBloom.mm).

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

// shaders/postprocess/LDRBloom_3DPass.metal LdrBloomUniforms
struct LdrBloomUniforms {
    f32 model[16];
    f32 modelViewProj[16];
    f32 color[4];  // PS_BloomColor
    f32 bloomMul[4];  // VS_Global.f4_bloomMul (c6)
};

}  // namespace detail
}  // namespace Host::Render
