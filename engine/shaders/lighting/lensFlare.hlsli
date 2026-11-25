// After lighting/lensFlare.fxh: a flare element's constants.
#ifndef ZD_LENS_FLARE_HLSLI
#define ZD_LENS_FLARE_HLSLI

#include "system/system.hlsli"

// One quad per flare element (VS_LensFlareParams, PS_LensFlareParams); the CPU works out its
// centre, size, rotation and colour like the original.
struct FlareElement {
    float4 centerHalf;  // xy: centre (screen uv, y up); z: half width before the screen aspect; w: half height
    float4 rotation;    // x cos, y sin; z: 1 = UVs flipped (flag 1, left half); w: screen width / height
    float4 color;       // PS_LensFlareParams.color
    float4 dirt;        // x: 1 = USE_DIRT_TEXTURE; y: 1 = restore the PC's crushed dirt (raw texture), z: its scale
    uint flare;         // index into the visibility buffer
};

#endif
