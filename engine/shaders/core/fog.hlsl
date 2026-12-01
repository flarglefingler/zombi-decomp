// After core/fog.fx: the fog pass over the lit scene (lighting.md, Fog and smog).
#include "include/CommonReg.hlsli"
#include "include/ReadGBuffer.hlsli"
#include "rabbids/smog.hlsli"

Texture2D<float> depth : SHADER_TEXTURE(0);

// ps_Fog_Smog (tech_Fog_Smog; its vs_Fog_Quad is core/utils.hlsl's vs_Copy): the fog colour
// with the transmission in alpha, blended as src * (1 - a) + dst * a over the lit scene. The
// pass's depth-stencil state keeps it to the pixels a G-buffer draw marked (0x518F50: the
// stencil test, Device.mm `fogStencil`), so the shader draws every pixel it is given.
float4 ps_Fog_Smog(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    return float4(frame.worldFog.rgb, fogTransmission(viewDepth(depth, uv)));
}
