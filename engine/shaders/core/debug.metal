// Debug passes (ours).

#include "include/gbuffer.h"

// ZD_PICK: a draw marks itself when it covers the picked pixel (a 1x1 scissor): id = draw * 2,
// + 1 when drawn without the depth test.
[[early_fragment_tests]] fragment void fs_pick(GBufferVertexOut in [[stage_in]],
                                               device atomic_uint* hits [[buffer(3)]],
                                               constant uint& id [[buffer(4)]]) {
    atomic_fetch_or_explicit(&hits[id / 2], (id & 1) ? 2u : 1u, memory_order_relaxed);
}
