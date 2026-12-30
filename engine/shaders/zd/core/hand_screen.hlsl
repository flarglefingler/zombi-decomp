#include "system/system.hlsli"

Texture2D<float4> source : SHADER_TEXTURE(0);
Texture2D<float4> glass : SHADER_TEXTURE(1);
Texture2D<float4> chevron : SHADER_TEXTURE(2);
SamplerState linearClamp : SHADER_SAMPLER(0);
cbuffer HandScreen : SHADER_CBUFFER(0) {
    float inverseGamma;
};

// Ours, not the game's (a ZD_VR build, docs/after-finishing/vr.md): the scanner's camera's picture onto the image of the screen
// in the player's hand, at that image's size, with the display's gamma.
float4 ps_HandScreen(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    return float4(pow(saturate(source.Sample(linearClamp, uv).rgb), float3(inverseGamma, inverseGamma, inverseGamma)), 1.0);
}

// The scope's: the view behind the game's own scope glass (its scratches, and its rim's dark gradient), with black lines and the
// game's chevron, whose tip is the aim. `at` is in the eyepiece's radii.
float4 ps_ScopeScreen(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    static const float kGlassRadius = 0.485;  // of its texture's width: its dark rim is inside the eyepiece
    static const float kLine = 0.011;        // half its width
    static const float kChevron = 0.205;     // half its texture's width here, as large as in the game's scope
    static const float kTip = 0.715;         // down its texture, which has the tip below
    const float2 at = uv * 2.0 - 1.0;
    float3 colour = saturate(source.Sample(linearClamp, uv).rgb);

    const float4 over = glass.Sample(linearClamp, 0.5 + at * kGlassRadius);
    colour = lerp(colour, over.rgb * 0.5, over.a);
    colour += over.rgb * 0.05 + saturate(over.rgb - 0.55) * 0.6;  // its haze and its scratches catch the light
    colour *= 1.0 - 0.75 * smoothstep(0.5, 0.95, length(at));  // the tube's shade
    colour *= smoothstep(kLine, kLine * 1.6, min(abs(at.x), abs(at.y)));

    const float2 mark = float2(0.5 + at.x / (2.0 * kChevron), kTip - at.y / (2.0 * kChevron));
    const float4 lit = chevron.Sample(linearClamp, mark);
    if (all(mark > 0.0) && all(mark < 1.0)) colour = lerp(colour, lit.rgb, lit.a);
    return float4(pow(colour, float3(inverseGamma, inverseGamma, inverseGamma)), 1.0);
}
