// No .fx counterpart: the G-buffer's depth as the game's depth readers see it. On PC the game
// keeps each pixel's view z in the G-buffer (the normal target's w, ReadGBuffer.fxh with
// SEPARATE_DEPTH 0), written by the draw's own shader, so a draw with a depth range (draw mask
// 0x100, the first-person arms: the viewport's MaxZ below 1, 0x5A5B80) still reads back at its
// true depth. The engine reads the depth buffer instead (include/ReadGBuffer.hlsli); when a frame drew
// such a draw, this pass writes a copy of the depth with the range undone (the draw's 1 - MaxZ is
// in the normal target's w, rabbids/basic.hlsl), which the readers take in its place
// (Render/Metal/VisualItems.mm). Other pixels are copied as they are.

#include "system/system.hlsli"

Texture2D<float> depth : SHADER_TEXTURE(0);
Texture2D<float4> normal : SHADER_TEXTURE(1);

float fs_gbuffer_depth(float4 position : SV_Position) : SV_Depth {
    const uint2 px = uint2(position.xy);
    const float z = depth.Load(int3(px, 0));
    const float range = normal.Load(int3(px, 0)).w;  // 1 - MaxZ
    return range > 0.0 && z < 1.0 ? z / (1.0 - range) : z;
}
