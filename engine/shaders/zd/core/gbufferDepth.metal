// No .fx counterpart: the G-buffer's depth as the game's depth readers see it. On PC the game
// keeps each pixel's view z in the G-buffer (the normal target's w, ReadGBuffer.fxh with
// SEPARATE_DEPTH 0), written by the draw's own shader, so a draw with a depth range (draw mask
// 0x100, the first-person arms: the viewport's MaxZ below 1, 0x5A5B80) still reads back at its
// true depth. The engine reads the depth buffer instead (include/ReadGBuffer.h); when a frame drew
// such a draw, this pass writes a copy of the depth with the range undone (the draw's 1 - MaxZ is
// in the normal target's w, rabbids/basic.metal), which the readers take in its place
// (Render/Metal/visual_items.mm). Other pixels are copied as they are.

#include "system/system.h"

struct DepthOut {
    float depth [[depth(any)]];
};

fragment DepthOut fs_gbuffer_depth(QuadOut in [[stage_in]],
                                   depth2d<float> depth [[texture(0)]],
                                   texture2d<float> normal [[texture(1)]]) {
    const uint2 px = uint2(in.position.xy);
    const float z = depth.read(px);
    const float range = normal.read(px).w;  // 1 - MaxZ
    DepthOut out;
    out.depth = range > 0.0 && z < 1.0 ? z / (1.0 - range) : z;
    return out;
}
