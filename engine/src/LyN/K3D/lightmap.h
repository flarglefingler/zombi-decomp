#pragma once

#include <unordered_map>

#include "Resource/ResourceContainer.h"

// Lightmap lists (.lml, tag LML). A world's lighting layer references one through its
// .mdf; it gives each visual instance (.vii) its own lightmap texture.
// Format notes: docs/formats/lighting.md.
namespace LyN::K3D {

struct LightmapEntry {
    // slot 0 (plain) or slot 1 (RNM1): its m_colorScaleAndOffset is the shader's PS_LMScale/PS_LMOffset
    u32 textureKey = 0;
    u16 type = 0;        // number of textures: 1 plain lightmap (USE_LIGHTMAP), 3 RNM (USE_RNM)
    u16 width = 0;
    u16 height = 0;

    // Type 3: the three RNM lightmaps by slot. 0x5297C0 fetches them with 0x4D2360(1), (2), (3) and binds them to
    // stages 9, 10 and 11; rnmKeys[0] is slot 1 (= textureKey), [1] slot 2, [2] slot 3. The file lists the three
    // in either order of its first two (the Nursery's 32 entries: slots 2, 1, 3).
    u32 rnmKeys[3] = {};
    bool rnm() const { return type == 3; }
};

// .vii key -> lightmap
using LightmapList = std::unordered_map<u32, LightmapEntry>;

LightmapList parseLightmapList(const LyN::Resource::Resource& resource);  // throws core::LoadError

}  // namespace LyN::K3D
