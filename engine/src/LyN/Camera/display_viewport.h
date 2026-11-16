#pragma once

#include "Gear/Core/Types.h"

// The game's viewport in the window: the display object's (DAT_00D93F68) screen ratio and the
// rectangle it lays the 3D view, the post chain, FIRe and every menu into (docs/formats/postprocess.md,
// The game's viewport in the window).
namespace LyN::K3D {

// 0x48D240: the aspect a screen ratio stands for (0 free, 1 4:3, 2 2.4, 3 16:9, 4 16:10, 5 5:4, 6 1:1,
// 7 3:2); -1 for any other
f32 ratioAspect(u32 ratio);

struct Viewport {
    u32 x = 0, y = 0, width = 0, height = 0;
    bool covers(u32 windowWidth, u32 windowHeight) const {
        return x == 0 && y == 0 && width == windowWidth && height == windowHeight;
    }
};

// 0x48D2D0 (the stretch flag +0 is never set): the window letterboxed (taller than the ratio) or
// pillarboxed (wider) to the ratio's aspect, centred; a free ratio (0) keeps the whole window
Viewport displayViewport(u32 ratio, u32 windowWidth, u32 windowHeight);

}  // namespace LyN::K3D
