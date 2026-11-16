#pragma once

#include "Gear/Core/Types.h"
#include "Abi/Handles.h"

// The K3D_* natives of the AI function table (Abi/AiFunctionTable.h) that set the renderer's
// globals; the views manager's init and update call them (rabbids::ViewportManager, 0x102E09A0,
// 0x102E0A60). The renderer reads them: the ratio lays the game's viewport in the window
// (display_viewport.h), and the uncovered part of the screen is cleared to the colour every frame.
namespace LyN::K3D {

// 603, exe 0x6BE560: the render's ratio (DAT_00D93F68 +4), the AI integer's low word
void K3D_RatioSet(i64 ratio);

// 2413, exe 0x6BE350 -> 0x479180: the screen's uncovered part cleared (+0x2E4: on unless both of
// the integer's words are 0) with that colour (+0x2E8)
void K3D_ClearUncoveredScreenSet(i64 on, u32 colour);

// 2426, exe 0x6BE470: the levels of detail's offset (DAT_00D9717C, a byte)
void K3D_LodOffsetSet(i64 offset);

struct RenderGlobals {
    u32 ratio = 3;  // the display object's constructor (0x48D200) sets +4 to 3
    bool clearUncovered = false;
    u32 clearColour = 0;
    u8 lodOffset = 0;
};

const RenderGlobals& renderGlobals();

}  // namespace LyN::K3D
