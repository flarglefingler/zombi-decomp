// After include/ReadGBuffer.fxh: the G-buffer's targets and reading them.
#ifndef ZD_READ_GBUFFER_HLSLI
#define ZD_READ_GBUFFER_HLSLI

#include "include/CommonReg.hlsli"

static const float kBiasAlbedoFactor = 2.0;  // BIAS_ALBEDO_FACTOR: the G-buffer holds albedo / 2
static const float kSpecPowerScale = 100.0;  // the light params hold specular power / 100 (UV1ParamsMap.g * 100 in basic.fx's forward path)
static const float kBackgroundDepth = 10000.0;  // GBufferZRead where nothing opaque was drawn (FillHole on PC)

// GBuffer_ps_Output: the targets GBufferWrite fills.
struct GBufferOut {
    float4 albedo : SV_Target0;
    float4 normal : SV_Target1;
    float4 precomp : SV_Target2;
    float4 lightParams : SV_Target3;
};

// fGetLinearZ: a depth-buffer value as view z in metres, straight from the projection (not through
// a world position, which loses centimetres to rounding hundreds of metres from the origin).
float linearZ(float z) {
    return frame.zBufferParam.x / (z - frame.zBufferParam.y);
}

// View-space depth like GBufferZRead on PC: the G-buffer normal target's w, view z in metres.
// Where nothing opaque was drawn the FillHole pass (0x4BCA80, core/utils.fx tech_FillZPos) wrote
// 10000 (hard-coded on PC).
float viewDepth(Texture2D<float> depth, float2 uv) {
    uint width, height;
    depth.GetDimensions(width, height);
    const uint2 size = uint2(width, height);
    const uint2 px = min(uint2(uv * float2(size)), size - 1);
    const float z = depth.Load(int3(px, 0));
    if (z >= 1.0) return kBackgroundDepth;
    return linearZ(z);
}

#endif
