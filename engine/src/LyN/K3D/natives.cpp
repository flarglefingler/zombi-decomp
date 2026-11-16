#include "K3D/natives.h"

namespace LyN::K3D {

namespace {
RenderGlobals g_globals;
}  // namespace

const RenderGlobals& renderGlobals() { return g_globals; }

void K3D_RatioSet(i64 ratio) { g_globals.ratio = u32(ratio); }

void K3D_ClearUncoveredScreenSet(i64 on, u32 colour) {
    g_globals.clearUncovered = on != 0;
    g_globals.clearColour = colour;
}

void K3D_LodOffsetSet(i64 offset) { g_globals.lodOffset = u8(offset); }

}  // namespace LyN::K3D
