#include "system/system.hlsli"

Texture2D<float4> source : SHADER_TEXTURE(0);
Texture2D<float4> glass : SHADER_TEXTURE(1);
Texture2D<float4> chevron : SHADER_TEXTURE(2);
Texture2D<float> depth : SHADER_TEXTURE(3);
SamplerState linearClamp : SHADER_SAMPLER(0);
cbuffer HandScreen : SHADER_CBUFFER(0) {
    float inverseGamma;
    float mapDrawn;
    float2 margin;
};
cbuffer PadSheet : SHADER_CBUFFER(1) {
    float4 place;      // the view's on the screen, or the tab's: its middle and half its size; inside the margin
    float sheetEdge;   // the backpack's lower edge, inside the margin
    float backTab;     // the tab is the one that closes it
    float ground;      // the map's blue one, or none
    float padding;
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
    static const float kLine = 0.007;        // half its width
    static const float kChevron = 0.15;     // half its texture's width here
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

// The pad's: the minimap's view where it drew something, on a dark blue ground under the movie's own grid. The Wii U's
// images of that ground (HUD_MAPGRILLE, HUD_MAPCACHE) are not in the PC's files: this one is ours.
float4 ps_MapScreen(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    static const float3 kGround = float3(0.012, 0.05, 0.082);
    const float2 at = uv * 2.0 - 1.0;
    const float2 view = ((uv - margin) / (1.0 - 2.0 * margin) - place.xy) / place.zw;
    float3 colour = ground * kGround * (1.0 - 0.25 * dot(at, at));

    uint width, height;
    depth.GetDimensions(width, height);
    const int3 pixel = int3(min(uint2(saturate(view) * float2(width, height)), uint2(width - 1, height - 1)), 0);
    if (all(saturate(view) == view) && mapDrawn > 0.5 && depth.Load(pixel) < 1.0) colour = source.Sample(linearClamp, view).rgb;
    return float4(pow(saturate(colour), float3(inverseGamma, inverseGamma, inverseGamma)), 1.0);
}

// The backpack (in `source`) coming down over the map's last picture (in `glass`)
float4 ps_PadSheet(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const float at = (uv.y - margin.y) / (1.0 - 2.0 * margin.y);
    const float2 sheet = float2(uv.x, uv.y + (1.0 - sheetEdge) * (1.0 - 2.0 * margin.y));
    const bool map = sheetEdge < 1.0 && (at > sheetEdge || sheetEdge <= 0.0);
    const float3 under = glass.Sample(linearClamp, uv).rgb, over = source.Sample(linearClamp, sheet).rgb;
    return float4(map ? under : over, 1.0);
}

// The tab on the sheet's edge, ours: the Wii U's is not in the PC's files. Its far corners are round and its near side goes on
// under the edge: the black one hangs below the sheet, the pale one stands inside it. The word is STR's.
float4 ps_PadTab(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    static const float kWide = 1.6;     // the screen's width over its height; the rest in its height
    static const float kRound = 0.075;
    static const float kRim = 0.005;
    static const float kUnder = 0.2;
    const float2 at = (uv - margin) / (1.0 - 2.0 * margin);
    const bool back = backTab > 0.5;
    if (back ? sheetEdge < 1.0 && at.y > sheetEdge : sheetEdge > 0.0 && at.y < sheetEdge) discard;

    const float2 size = float2(place.z * kWide, place.w + kUnder * 0.5);
    const float2 from = float2((at.x - place.x) * kWide, (at.y - place.y) * (back ? -1.0 : 1.0) + kUnder * 0.5);
    const float2 corner = abs(from) - size + kRound;
    const float outside = length(max(corner, 0.0)) + min(max(corner.x, corner.y), 0.0) - kRound;
    const float soft = max(fwidth(outside), 1e-4);
    const float rim = smoothstep(-kRim - soft, -kRim + soft, outside);
    const float3 colour = back ? lerp(float3(0.62, 0.60, 0.53), float3(0.30, 0.29, 0.25), rim) : (0.10 * rim).xxx;
    return float4(pow(colour, float3(inverseGamma, inverseGamma, inverseGamma)), 1.0 - smoothstep(-soft, soft, outside));
}
