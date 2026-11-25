// After include/ReadGBuffer.h (ReadGBuffer.fxh): the G-buffer's targets.
#ifndef ZD_READ_GBUFFER_HLSLI
#define ZD_READ_GBUFFER_HLSLI

#include "include/CommonReg.hlsli"

static const float kBiasAlbedoFactor = 2.0;  // BIAS_ALBEDO_FACTOR: the G-buffer holds albedo / 2
static const float kSpecPowerScale = 100.0;  // the light params hold specular power / 100

// GBuffer_ps_Output: the targets GBufferWrite fills.
struct GBufferOut {
    float4 albedo : SV_Target0;
    float4 normal : SV_Target1;
    float4 precomp : SV_Target2;
    float4 lightParams : SV_Target3;
};

#endif
