#pragma once

// The LDR bloom's constant block, used by AmbientOcclusionBloom.mm to draw the K3D_material_LDRBloom layers into the
// bloom's batch buffer. It must match LdrBloomUniforms in shaders/postprocess/LDRBloom_3DPass.metal byte for byte
// (Materials.h holds the layer's material, LdrBloomMaterial).

#include "Gear/Types.h"

namespace Host::Render {
namespace detail {

// shaders/postprocess/LDRBloom_3DPass.metal LdrBloomUniforms
struct LdrBloomUniforms {
    f32 model[16];
    f32 modelViewProj[16];
    f32 color[4];     // PS_BloomColor
    f32 bloomMul[4];  // VS_Global.f4_bloomMul (c6)
};

}  // namespace detail
}  // namespace Host::Render
