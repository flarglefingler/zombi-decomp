// After editor/picking_Rendering.fx: ZD_PICK, which draws are visible at a pixel. The editor's
// tech_Picking draws each element in its own colour (VS_f4_PickingElemColor) and reads the pixel
// back; here each draw marks itself in a buffer instead, so every draw covering the pixel shows,
// not only the nearest. The draws go through rabbids/basic.hlsl's GM_vs_Main.

#include "rabbids/basic.hlsli"

RWStructuredBuffer<uint> hits : SHADER_RWBUFFER(3);
cbuffer PickDraw : SHADER_CBUFFER(4) {
    uint id;
};

// PS_Picking: a draw marks itself when it covers the picked pixel (a 1x1 scissor): id = draw * 2,
// + 1 when drawn without the depth test.
[earlydepthstencil] void PS_Picking(GBufferVertexOut input) {
    InterlockedOr(hits[id / 2], (id & 1) ? 2u : 1u);
}
