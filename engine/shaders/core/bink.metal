// PC cache core/bink.fx, YCrCbToRGBNoPixelAlpha / YCrCbAToRGBA. The constants
// occur in fxlist_PC.fxl as well as the PC source; 0x4B62B0 selects the variants.
#include <metal_stdlib>
using namespace metal;

struct VideoVertex {
    float4 position [[position]];
    float2 uv;
};

vertex VideoVertex VS_Bink(uint vid [[vertex_id]]) {
    constexpr float2 positions[3] = {float2(-1, -1), float2(3, -1), float2(-1, 3)};
    VideoVertex out;
    out.position = float4(positions[vid], 0, 1);
    out.uv = float2((positions[vid].x + 1.0f) * 0.5f, (1.0f - positions[vid].y) * 0.5f);
    return out;
}

fragment float4 PS_Bink(VideoVertex in [[stage_in]],
                        texture2d<float> texY [[texture(0)]],
                        texture2d<float> texCr [[texture(1)]],
                        texture2d<float> texCb [[texture(2)]],
                        texture2d<float> texA [[texture(3)]],
                        sampler sampleState [[sampler(0)]],
                        constant uint& hasAlpha [[buffer(0)]]) {
    const float y = texY.sample(sampleState, in.uv).r;
    const float cr = texCr.sample(sampleState, in.uv).r;
    const float cb = texCb.sample(sampleState, in.uv).r;
    // Exact PC cache constants; the texture input is the Bink decoder's separate
    // Y, Cr, Cb and optional A 8-bit planes (0x6AE270, 0x4B62B0).
    float4 p = y * 1.164123535f;
    p += float4(1.595794678f, -0.813476563f, 0, 0) * cr;
    p += float4(0, -0.391448975f, 2.017822266f, 0) * cb;
    p += float4(-0.87065506f, 0.529705048f, -1.081668854f, 0);
    p.w = hasAlpha ? texA.sample(sampleState, in.uv).r : 1.0f;
    return p;
}
