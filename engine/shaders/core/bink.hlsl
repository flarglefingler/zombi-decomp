// PC cache core/bink.fx, YCrCbToRGBNoPixelAlpha / YCrCbAToRGBA. The constants
// occur in fxlist_PC.fxl as well as the PC source; 0x4B62B0 selects the variants.
#include "system/system.hlsli"

static const float2 kPositions[3] = {float2(-1, -1), float2(3, -1), float2(-1, 3)};

void binkVertex(uint vid, bool fullScreen, out float4 position, out float2 uv) {
    position = float4(kPositions[vid], 0, 1);
    uv = float2((kPositions[vid].x + 1.0f) * 0.5f, (1.0f - kPositions[vid].y) * 0.5f);
    if (!fullScreen) uv.y = 1.0f - uv.y;
}

void VS_Bink(uint vid : SV_VertexID, out float4 position : SV_Position, out float2 uv : TEXCOORD0) {
    binkVertex(vid, true, position, uv);
}

// 0x4B8060 -> 0x4B7B30(0) selects VideoPlayer's unflipped VS (cache key
// 0x0004): clip.y = 2*v-1. The full-screen caller 0x4B7F60 passes 1, selecting
// key 0x0184 with clip.y = 1-2*v. Keep the material target's opposite Y origin.
void VS_BinkTexture(uint vid : SV_VertexID, out float4 position : SV_Position, out float2 uv : TEXCOORD0) {
    binkVertex(vid, false, position, uv);
}

Texture2D<float4> texY : SHADER_TEXTURE(0);
Texture2D<float4> texCr : SHADER_TEXTURE(1);
Texture2D<float4> texCb : SHADER_TEXTURE(2);
Texture2D<float4> texA : SHADER_TEXTURE(3);
Texture2D<float4> image : SHADER_TEXTURE(0);  // PS_BootImage's slot 0
SamplerState sampleState : SHADER_SAMPLER(0);
cbuffer BinkAlpha : SHADER_CBUFFER(0) {
    uint hasAlpha;
};
cbuffer BootAlpha : SHADER_CBUFFER(0) {
    float alpha;
};

float4 PS_Bink(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    const float y = texY.Sample(sampleState, uv).r;
    const float cr = texCr.Sample(sampleState, uv).r;
    const float cb = texCb.Sample(sampleState, uv).r;
    // Exact PC cache constants; the texture input is the Bink decoder's separate
    // Y, Cr, Cb and optional A 8-bit planes (0x6AE270, 0x4B62B0).
    float4 p = y * 1.164123535f;
    p += float4(1.595794678f, -0.813476563f, 0, 0) * cr;
    p += float4(0, -0.391448975f, 2.017822266f, 0) * cb;
    p += float4(-0.87065506f, 0.529705048f, -1.081668854f, 0);
    if (hasAlpha)
        p.w = texA.Sample(sampleState, uv).r;
    else
        p.w = 1.0f;
    return p;
}

// 0xBC1F10 -> 0x480D90 draws LaunchScreen.tex with the alpha in its
// 0xAARRGGBB vertex colour, over a black-cleared boot target.
float4 PS_BootImage(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target0 {
    // The boot quad's TEX coordinates run top-to-bottom in the PC 2D path
    // (0x480D90); VS_Bink's video planes use the opposite Y origin.
    const float4 colour = image.Sample(sampleState, float2(uv.x, 1.0f - uv.y));
    return float4(colour.rgb * colour.a * alpha, 1.0f);
}
