// After core/fog.fx: the fog pass over the lit scene (lighting.md, Fog and smog).
#include "include/CommonReg.hlsli"
#include "include/ReadGBuffer.hlsli"
#include "rabbids/smog.hlsli"

Texture2D<float> depth : SHADER_TEXTURE(0);

// ps_Fog_Smog (tech_Fog_Smog; its vs_Fog_Quad is core/utils.hlsl's vs_Copy): the fog colour
// with the transmission in alpha, blended as src * (1 - a) + dst * a over the lit scene. Only
// where geometry was drawn (the original tests a stencil bit the G-buffer sets; not verified).
float4 ps_Fog_Smog(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const uint2 px = uint2(position.xy);
    if (depth.Load(int3(px, 0)) >= 1.0) discard;
    return float4(frame.worldFog.rgb, fogTransmission(viewDepth(depth, uv)));
}
