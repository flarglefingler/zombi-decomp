// lighting/shadowMap.fx: depth only, for the spot lights' shadow maps.

#include "include/common.h"

// Depth only, for shadow maps.
vertex float4 vs_shadow(VertexIn in [[stage_in]],
                        constant float4x4& lightViewProj [[buffer(1)]],
                        constant DrawUniforms& draw [[buffer(2)]]) {
    return lightViewProj * (draw.model * float4(in.position, 1.0));
}
