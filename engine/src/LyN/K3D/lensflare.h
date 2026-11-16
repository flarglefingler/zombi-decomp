#pragma once

#include <vector>

#include "Resource/ResourceContainer.h"

// Lens flares (.lns, tag LNS, version 6 everywhere). An object carries one as component
// class 83. Loader 0x8342A0; drawn by 0xC13C60 into the post chain's lens flare buffer
// (lighting/lensFlare.fx). Format notes: docs/formats/postprocess.md.
namespace LyN::K3D {

struct LensFlare {
    // One screen-space sprite (0x44 bytes in the engine).
    struct Element {
        u32 texture = 0;         // +0x00: samp_LensFlare
        u32 dirt = 0;            // +0x04: samp_dirtTex, sampled in screen space (USE_DIRT_TEXTURE)
        u32 flags = 0;           // +0x08: 1 rotate toward the light, 2 size / 4 aspect / 8 alpha lerp by
                                 //        the light's distance from the screen centre, 0x20 world size
        u32 blend = 14;          // +0x0C: blend state; 14 = SrcAlpha / One
        f32 size[2] = {1, 1};    // +0x10, +0x14: height, in screen heights (or metres with flag 0x20)
        f32 position = -1;       // +0x18: along the flare axis; -1 at the light, 1 mirrored
        f32 edgeFade = 1;        // +0x1C: alpha * (1 - sqrt(2) * distance from the centre), clamped
        f32 intensity = 1;       // +0x20: colour multiplier
        u32 color = 0xFFFFFFFF;  // +0x24: bytes x, y, z (first byte into the constant's x)
        f32 alpha[2] = {1, 1};   // +0x28, +0x2C
        f32 aspect[2] = {1, 1};  // +0x30, +0x34: width / height
        f32 extra[2] = {};       // +0x38, +0x3C
        f32 rotation = 0;        // +0x40: degrees
    };

    u32 modifierFlags = 0;       // the header's mu32_Flags: bit 2 rendered from the start (0x63EBC0)
    u32 viewports = 0xFFFF;
    u32 flags = 0;               // +0x28: 2 fade in with distance, 4 fade out with distance
    f32 fadeIn[2] = {};          // +0x2C, +0x30: distances (metres)
    f32 fadeOut[2] = {};         // +0x34, +0x38
    f32 smoothing = 0.25f;       // +0x3C: per-frame approach of the visibility
    f32 intensity = 1;           // +0x44 (clamped to 0..1)
    u32 curve = 0;               // optional .crv
    f32 boxMin[3] = {}, boxMax[3] = {};  // occlusion query box, object space
    std::vector<Element> elements;
};

LensFlare parseLensFlare(const LyN::Resource::Resource& resource);  // throws core::LoadError

}  // namespace LyN::K3D
