// Ours, for lighting/environmentLight.hlsl's run-time captures: the game draws the capture's
// faces straight into its packed A2R10G10B10 cube; the engine renders each face with its own
// scene pass (half-float, real units) and packs it here. No .fx counterpart.

#include "system/system.hlsli"
#include "postprocess/hdr.hlsli"

Texture2D<float4> scene : SHADER_TEXTURE(0);

// A face of the capture: the lit scene stored like the original's light buffer (colour / 4,
// clamped by the A2R10G10B10 format). The engine's camera is right-handed, so it sees each face
// mirrored left to right compared with the original's (left-handed) face cameras.
float4 fs_env_pack(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    uint width, height;
    scene.GetDimensions(width, height);
    const uint2 px = uint2(position.xy);
    const float3 c = scene.Load(int3(width - 1 - px.x, px.y, 0)).rgb;
    return float4(c / kMaxRgb10a2Range, 1.0);
}
