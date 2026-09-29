#pragma once

#include <string>
#include <vector>

#include "res/resource.h"

// Materials. A mesh's .mat lists .mta materials; a mesh element picks entry element.index.
// A .mta has layers; each layer's class (K3D_material_<name>) reads its own data.
// Format notes: docs/formats/material.md.
namespace k3d {

enum class AlphaMode : u8 {
    Opaque,  // G-buffer pass
    Mask,    // USE_ALPHATEST
    Blend,   // forward pass with USE_ALPHABLEND
};

struct MaterialLayer {
    std::string className;  // e.g. "BasicRabbids" -> K3D_material_BasicRabbids
    std::string name;
    u32 subMaterialKey = 0;
    u32 classVersion = 0;
    u32 classFlags = 0;
    // Texture keys in shader-sampler order where known; for every decoded class,
    // textureSlots[0] is the diffuse (samp_DiffuseMap). 0 = empty slot.
    std::vector<u32> textureSlots;
    AlphaMode alpha = AlphaMode::Opaque;
    bool classDecoded = false;

    // Per texture slot: colour and intensity (slot 0's give f4_Diffuse1Multiplier) and an
    // enable flag; a slot is used when its key and flag are both non-zero.
    struct SlotParams {
        f32 color[4] = {1, 1, 1, 1};
        f32 intensity = 1;
        u32 enabled = 1;
    };
    std::vector<SlotParams> slotParams;

    // BasicRabbids fields (defaults from its constructor, 0x4FFBB0); how its shader key
    // builder (0x4FFDC0) uses them is in the comments.
    u32 rgbaoMode = 0;              // +0x5C: slot 3 as 1 USE_AO, 2 USE_SELFILLUM, 3 both
    f32 rim[4] = {1, 4, 0.5f, 0};   // +0xF0: rim mul, rim power, normal tweening, spec cube intensity
    f32 params104[4] = {1, 1, 1, 1};  // +0x104, not used by the shader constants
    f32 alphaThreshold = 0.5f;      // +0x60: f4_AlphaThreshold.x

    // PS_MatConst as the key builder sets it.
    void diffuseMultiplier(f32 out[4]) const;  // slot 0 colour * intensity
    f32 rimPower() const { return rim[1]; }     // f4_RimParams.x
    f32 rimMul() const { return rim[0]; }       // f4_RimParams.y
    f32 specCubeIntensity() const { return rim[3] * 0.25f; }  // f4_RimParams.w
};

// BasicRabbids flags (+0x50) the renderer uses.
namespace BasicRabbidsFlags {
constexpr u32 kAlphaTest = 0x40;
constexpr u32 kUv2Details = 0x800;     // USE_UV2DETAILS: RGBAO sampled with the second UV set
constexpr u32 kRim = 0x1000;           // USE_RIM
constexpr u32 kRimVertexNormal = 0x2000;  // USE_RIM_VERTEX_NORMAL
}  // namespace BasicRabbidsFlags

struct Material {
    // Class data has no length, so layers after an undecoded class are missing.
    std::vector<MaterialLayer> layers;

    u32 diffuseKey() const;
    // samp_UV1ParamsMap (BasicRabbids slot 2, "_ENC" textures): r specular intensity,
    // g specular power / 100, b cubemap blur, a vertex colour blend.
    u32 uv1ParamsKey() const;
    u32 rgbaoKey() const;  // samp_RGBAO (slot 3), 0 when unused
    u32 normalMapKey() const;  // samp_NormalMap (slot 1, USE_BUMP_TEXTURE), 0 when unused
    const MaterialLayer* basicRabbids() const;  // the base layer when it's a decoded BasicRabbids
    AlphaMode alpha() const { return layers.empty() ? AlphaMode::Opaque : layers[0].alpha; }
};

std::vector<u32> parseMaterialList(const res::Resource& resource);  // .mat: .mta keys
Material parseMaterial(const res::Resource& resource);               // .mta

}  // namespace k3d
