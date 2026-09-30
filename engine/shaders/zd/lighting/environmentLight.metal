// Ours, for lighting/environmentLight.metal's run-time captures: the game draws the capture's
// faces straight into its packed A2R10G10B10 cube; the engine renders each face with its own
// scene pass (half-float, real units) and packs it here. No .fx counterpart.

#include "system/system.h"
#include "postprocess/hdr.h"

// A face of the capture: the lit scene stored like the original's light buffer (colour / 4,
// clamped by the A2R10G10B10 format). The engine's camera is right-handed, so it sees each face
// mirrored left to right compared with the original's (left-handed) face cameras.
fragment float4 fs_env_pack(QuadOut in [[stage_in]], texture2d<float> scene [[texture(0)]]) {
    const uint2 px = uint2(in.position.xy);
    const float3 c = scene.read(uint2(scene.get_width() - 1 - px.x, px.y)).rgb;
    return float4(c / kMaxRgb10a2Range, 1.0);
}
