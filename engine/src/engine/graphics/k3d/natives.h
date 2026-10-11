#pragma once

#include "core/types.h"
#include "abi/handles.h"

// The K3D_* natives of the AI function table (abi/ai_function_table.h) that set the renderer's
// globals; the views manager's init and update call them (rabbids::ViewportManager, 0x102E09A0,
// 0x102E0A60). Kept for the renderer to read. [I] Nothing reads them yet: what the exe's renderer
// does with them is the renderer's trace (docs/deviations.md T82).
namespace k3d {

i64 EVE_IsTrackRunning(zd_MDF* event, i64 track);
void EVE_PlayAll(zd_MDF* event);
void EVE_PlayTrack(zd_MDF* event, i64 track);
void EVE_StopAll(zd_MDF* event);
void EVE_ReinitAll(zd_MDF* event);
i64 EVE_GetCurrentFrameNumber(zd_MDF* event);
void EVE_Skip(zd_MDF* event);

// 603, exe 0x6BE560: the render's ratio (DAT_00D93F68 +4), the AI integer's low word
void K3D_RatioSet(i64 ratio);
// 2413, exe 0x6BE350 -> 0x479180: the screen's uncovered part cleared (+0x2E4: on unless both of
// the integer's words are 0) with that colour (+0x2E8)
void K3D_ClearUncoveredScreenSet(i64 on, u32 colour);
// 2426, exe 0x6BE470: the levels of detail's offset (DAT_00D9717C, a byte)
void K3D_LodOffsetSet(i64 offset);

struct RenderGlobals {
    u32 ratio = 0;
    bool clearUncovered = false;
    u32 clearColour = 0;
    u8 lodOffset = 0;
};
const RenderGlobals& renderGlobals();

}  // namespace k3d
