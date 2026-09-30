// After core/fog.fx: the fog pass over the lit scene (lighting.md, Fog and smog).

#include "include/CommonReg.h"
#include "include/ReadGBuffer.h"
#include "rabbids/smog.h"

// ps_Fog_Smog (tech_Fog_Smog; its vs_Fog_Quad is core/utils.metal's vs_Copy): the fog colour
// with the transmission in alpha, blended as src * (1 - a) + dst * a over the lit scene. Only
// where geometry was drawn (the original tests a stencil bit the G-buffer sets; not verified).
fragment float4 ps_Fog_Smog(QuadOut in [[stage_in]],
                            constant FrameUniforms& frame [[buffer(1)]],
                            depth2d<float> depth [[texture(0)]]) {
    uint2 px = uint2(in.position.xy);
    if (depth.read(px) >= 1.0) discard_fragment();
    return float4(frame.worldFog.rgb, fogTransmission(frame, viewDepth(frame, depth, in.uv)));
}
