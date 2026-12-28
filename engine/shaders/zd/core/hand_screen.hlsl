#include "system/system.hlsli"

Texture2D<float4> source : SHADER_TEXTURE(0);
SamplerState linearClamp : SHADER_SAMPLER(0);
cbuffer HandScreen : SHADER_CBUFFER(0) {
    float inverseGamma;
};

// Ours, not the game's (a ZD_VR build, docs/after-finishing/vr.md): the scanner's camera's picture onto the image of the screen
// in the player's hand, at that image's size, with the display's gamma.
float4 ps_HandScreen(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    return float4(pow(saturate(source.Sample(linearClamp, uv).rgb), float3(inverseGamma, inverseGamma, inverseGamma)), 1.0);
}
