// postprocess/LDRBloom_3DPass.fx tech_RenderBloom3D: the layers of class K3D_material_LDRBloom ("LDR Bloom
// Effect"), drawn by the bloom pass (0x4BAC30) into its batch buffer (po_TempBloomTex, cleared to 0, over
// the scene's depth, blend state 5 = One / One) before the brightpass; the buffer is then added to the
// brightpass result (ps_LdrBloomComposite below: 0x4BAC30's tech_Copy with blend state 5). Every pixel is
// the layer's texture (samp_Bloom, +0xD8, the white default when it is unused) times the layer's colour and
// intensity (PS_BloomColor, c7) times VS_Global.f4_bloomMul (c6, the pass's begin 0x4CB1E0).
// docs/formats/material.md, LDRBloom class data and draw; docs/formats/postprocess.md, Bloom. The .fx's
// second technique, tech_RenderMask, is the PostProcessMask class's.

#include "include/CommonReg.h"
#include "system/system.h"

// VS_Global (c6) and PS_BloomColor (c7), with the object's matrices (see DrawUniforms)
struct LdrBloomUniforms {
    float4x4 model;
    float4x4 modelViewProj;
    float4 color;     // f4_BloomColor: the colour times the intensity
    float4 bloomMul;  // VS_Global.f4_bloomMul
};

struct LdrBloomOut {
    float4 position [[position, invariant]];  // ISOLATE (see CMakeLists.txt)
    float2 uv;
    float4 color;
};

// VS_RenderBloom3D: GET_INSTANCE_POS, the mesh's first UVs, f4_Color = f4_bloomMul * f4_BloomColor
vertex LdrBloomOut vs_RenderBloom3D(VertexIn in [[stage_in]],
                                    constant FrameUniforms& frame [[buffer(1)]],
                                    constant LdrBloomUniforms& u [[buffer(2)]]) {
    LdrBloomOut out;
    out.position = u.modelViewProj * float4(in.position, 1.0);
    out.uv = in.uv0;
    out.color = u.bloomMul * u.color;
    return out;
}

// PS_RenderBloom3D: tex2D(samp_Bloom, uv) * color, added to the batch buffer (blend state 5, One / One,
// done here by reading the target)
fragment float4 ps_RenderBloom3D(LdrBloomOut in [[stage_in]],
                                 float4 batch [[color(0)]],
                                 texture2d<float> bloom [[texture(0)]],
                                 sampler s [[sampler(0)]]) {
    return batch + bloom.sample(s, in.uv) * in.color;
}

// The batch buffer added to the brightpass result (tech_Copy of postprocess_utils.fx, blend state 5): the
// view-sized buffer read bilinearly at the quarter-size target's pixels
fragment float4 ps_LdrBloomComposite(QuadOut in [[stage_in]],
                                     float4 bright [[color(0)]],
                                     texture2d<float> batch [[texture(0)]],
                                     sampler s [[sampler(0)]]) {
    return bright + batch.sample(s, in.uv);
}
