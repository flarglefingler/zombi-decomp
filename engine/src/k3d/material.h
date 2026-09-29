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
};

struct Material {
    std::vector<MaterialLayer> layers;  // only the first is complete (class data has no length)

    u32 diffuseKey() const;
    // samp_UV1ParamsMap (BasicRabbids slot 2, "_ENC" textures): r specular intensity,
    // g specular power / 100, b cubemap blur, a vertex colour blend.
    u32 uv1ParamsKey() const;
    AlphaMode alpha() const { return layers.empty() ? AlphaMode::Opaque : layers[0].alpha; }
};

std::vector<u32> parseMaterialList(const res::Resource& resource);  // .mat: .mta keys
Material parseMaterial(const res::Resource& resource);               // .mta

}  // namespace k3d
