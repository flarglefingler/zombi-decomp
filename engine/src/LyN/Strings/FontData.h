#pragma once

#include <array>
#include <optional>
#include <span>
#include <vector>

#include "BigFile/Archive.h"
#include "Resource/ResourceContainer.h"

namespace LyN::Strings {

// 0x54EFF0: TEX's optional font data. The PC allocates 256 four-float UV records
// followed by two scale floats; the texture dimensions are set by 0x518C40.
struct GlyphSource {
    std::array<std::array<f32, 4>, 256> uv{};  // u0,u1,v0,v1
    f32 scaleX = 1, scaleY = 1;
    u16 width = 0, height = 0;
    u32 textureKey = 0;
    f32 colorMul[4] = {1, 1, 1, 1};  // SimpleSprite VS_Element.f4_DiffuseColorMul
};

GlyphSource parseFontData(const LyN::Resource::Resource& resource);

// 0x517890 -> 0x518C40: one font source or null per .mat submaterial.
std::vector<std::optional<GlyphSource>> materialSources(const LyN::BigFile::Library& library,
                                                        std::span<const u32> submaterials);

}  // namespace LyN::Strings
