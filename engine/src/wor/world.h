#pragma once

#include <optional>
#include <vector>

#include "res/resource.h"

// Worlds (.wor, tag WOR_, version 3). A level is several worlds loaded together
// (_LA level art, _LD level design, _LGT lighting, _SND sound, _VFX effects, ...).
// Loader: zd_WOR_Load (0x6A35F0). Format notes: docs/formats/world.md.
namespace wor {

// HDR block of the render settings (0x47A920). Only the labelled vectors are named; the
// scalars are kept in file order until their consumers are found.
struct HdrSettings {
    u32 version = 0;
    f32 scalars[16] = {};         // in file order: +0x04 +0x08 +0x0C +0x14 +0x1C +0x24 [+0x18 +0x20 +0x28] +0x2C ...
    f32 blueShiftVector[4] = {};  // t_BlueShiftVector
    f32 luminanceVector[4] = {};  // t_LuminanceVector
    f32 gaussianVector[4] = {};   // t_GaussianVector
    f32 luminanceControl[4] = {}; // t_LuminanceControl: x, y clamp the adapted luminance (ReadExposure)
};

// The world's render settings (0x48A200); applied to the view by 0x480C60.
struct RenderSettings {
    u32 version = 0;
    u32 color9C = 0;      // +0x9C, handed to 0x476F20 (not identified yet)
    u32 ambient = 0;      // +0xA0 -> ps_GlobalLighting.f4_Ambient (bytes R, G, B)
    u32 colorA4 = 0;      // +0xA4
    f32 lightFactor = 1;  // +0xAC: multiplies lights flagged LightFlags::kScaleByWorldFactor
    f32 envIntensity = 1; // +0xC0: environment light multiplier (f4_ViewBoxCenter.w, 0x4B1490)
    u32 rimColor = 0xFFFFFFFF;  // +0xC4 -> ps_GlobalLighting.f4_rimColor
    HdrSettings hdr;
};

struct World {
    u32 key = 0;
    std::vector<u32> objectKeys;  // references the generic loader resolves (the object list)
    std::vector<res::Ref> refs;   // everything the world references, including its .mdf
    std::optional<RenderSettings> settings;  // missing when the section uses an unsupported layout
};

World parse(u32 key, const res::Resource& resource);  // throws core::LoadError

}  // namespace wor
