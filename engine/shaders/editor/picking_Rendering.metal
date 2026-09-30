// After editor/picking_Rendering.fx: ZD_PICK, which draws are visible at a pixel. The editor's
// tech_Picking draws each element in its own colour (VS_f4_PickingElemColor) and reads the pixel
// back; here each draw marks itself in a buffer instead, so every draw covering the pixel shows,
// not only the nearest. The draws go through rabbids/basic.metal's GM_vs_Main.

#include "rabbids/basic.h"

// PS_Picking: a draw marks itself when it covers the picked pixel (a 1x1 scissor): id = draw * 2,
// + 1 when drawn without the depth test.
[[early_fragment_tests]] fragment void PS_Picking(GBufferVertexOut in [[stage_in]],
                                                  device atomic_uint* hits [[buffer(3)]],
                                                  constant uint& id [[buffer(4)]]) {
    atomic_fetch_or_explicit(&hits[id / 2], (id & 1) ? 2u : 1u, memory_order_relaxed);
}
