#pragma once

#include <unordered_map>

#include "res/resource.h"

// Lightmap lists (.lml, tag LML). A world's lighting layer references one through its
// .mdf; it gives each visual instance (.vii) its own lightmap texture.
// Format notes: docs/formats/lighting.md.
namespace k3d {

struct LightmapEntry {
    u32 textureKey = 0;  // .tex; its m_colorScaleAndOffset is the shader's PS_LMScale/PS_LMOffset
    u16 type = 0;        // number of textures: 1 plain lightmap (USE_LIGHTMAP), 3 RNM (USE_RNM)
    u16 width = 0;
    u16 height = 0;
    u32 rnmKeys[3] = {}; // type 3: the three RNM lightmaps (textureKey = the first)
};

// .vii key -> lightmap
using LightmapList = std::unordered_map<u32, LightmapEntry>;

LightmapList parseLightmapList(const res::Resource& resource);  // throws core::LoadError

}  // namespace k3d
