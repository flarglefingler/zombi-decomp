#pragma once

// The texture projectors' constant block, used by Projectors.mm to draw a K3D_material_Projector layer's projections
// (up to four at once). It must match ProjUniforms in shaders/material/ProjectorMaterial.hlsl byte for byte
// (Materials.h holds the layer's material, ProjectorMaterial).

#include "Gear/Types.h"
#include "Render/Constants/GpuTypes.h"

namespace Host::Render {
namespace detail {

// The projections one draw carries (mat_worldToTexture1..4 and f4_ProjDirection1..4)
constexpr u32 kProjUniformsProjections = 4;

// Each projection's world-to-texture matrix: three registers of float4 (x, y, z, 1) . register j is the texture
// coordinate j
constexpr u32 kProjUniformsMatrixRows = 3;

// shaders/material/ProjectorMaterial.hlsl ProjUniforms
struct ProjUniforms {
    f32 model[16];
    f32 modelViewProj[16];
    f32 worldToTexture[kProjUniformsProjections * kProjUniformsMatrixRows][4];
    f32 projDirection[kProjUniformsProjections][4];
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
    u32 lights[kForwardLightIndexWords];
    u32 lightCounts[4];
};

}  // namespace detail
}  // namespace Host::Render
