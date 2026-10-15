#pragma once

#include "core/types.h"

// The PC menus' input (0x10009A60), the one reader every menu page and the start screen call
// (docs/gameplay/flow/front_end.md 2). It reads, in its mask's order, the keyboard (bit 4,
// 0x10007D40), the menu's own controller (bit 2, 0x10007270), the pads (bit 8, 0x100079B0) and the
// mouse (bit 1: the popup's buttons 0x100081F0, then the rows 0x10007F70), stopping at the first
// that gives a code; then it draws the pointer and wraps or clamps the selection.
namespace rabbids {

// The codes (0x10009A60's result)
enum zd_MenuCode : i32 {
    kMenuNone = 0,
    kMenuConfirm = 1,     // Return (VK 0x0D / 0x0E), pad A, a click on a row
    kMenuStart = 2,       // pad Start; a click with no rows (the start screen)
    kMenuBack = 3,        // Esc, pad B
    kMenuDown = 4,        // Down, pad down / left stick down (the selection + 1); a row hovered
    kMenuUp = 5,          // Up, pad up / left stick up (the selection − 1)
    kMenuRight = 6,       // Right, pad right / left stick right
    kMenuLeft = 7,        // Left, pad left / left stick left
    kMenuStickDown = 8,   // the right stick down (+ 1)
    kMenuStickUp = 9,     // the right stick up (− 1)
    kMenuStickRight = 10,
    kMenuStickLeft = 11,
    kMenuClickValue = 0xC,  // a click right of a row's label (its value)
    kMenuClickLabel = 0xD,  // a click on a row's label
    kMenuScrollUp = 0xE,    // a click beside a list of more than eight rows, in the upper half
    kMenuScrollDown = 0xF,  // ... in the lower half
    kMenuDelete = 0x10,     // Delete, pad Y
    kMenuPadX = 0x11,       // pad X
};

// 0x10009A60(selection, count, timer, zones, mask, device, pad): the code. `selection` moves with
// the arrows and the stick (+1 / −1) and to a hovered or clicked row, then wraps when `count` is
// under 9 and clamps otherwise; `timer` is the page's input timer (the menu's +0x84, which its
// update advances): nothing is read under 0.05 s, a held arrow or Delete repeats once it's past
// 0.2 s, and a move resets it. `zones` (its fourth argument) makes a click left or right of a
// row's right edge give 0xD or 0xC. The pointer is drawn (STR "/FFFFFFFF/+") once any input has
// given a code: the menu's flag +0xCC (0x101A6CE0 / 0x101AFED0), set by the first code, keeps it.
i32 zd_MenuInputRead(i32* selection, u32 count, f32* timer, bool zones, u32 mask);

}  // namespace rabbids
