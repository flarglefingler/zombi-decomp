#pragma once

#include "Gear/Core/Types.h"

namespace Rabbids {

// What the developer menus read as buttons. The DLL's pages read the pads' LyN masks (io::Interface
// vt+0xA4: A 1, B 2, X 4, Y 8, Start 0x200, up 0x1000, right 0x2000, down 0x4000, left 0x8000) and
// the controller's menu actions 0x200..0x207; a keyboard has neither in the menus' set, so the host's
// keys (the arrows and W, A, S, D, Return, Backspace/Escape: tools.cpp's debugMenuKey) are added
// as the same buttons ([I], docs/deviations.md T346).
class DebugInput {
public:
    // kFlyCombo is not a menu button: it stands for the pad's LB and RB held together (the Fly cheat's
    // combination, action 1), which a keyboard has no key for; the host sends it every frame the key is held
    enum Button : u8 { kUp, kDown, kLeft, kRight, kConfirm, kBack, kStart, kX, kY, kFlyCombo, kCount };

    // A key the host saw (any thread of the frame's update)
    static void hostPress(Button button);

    // Once a frame: the pads' presses and the host's become this frame's
    static void frame();

    // This frame's press of the button
    static bool pressed(Button button);
};

}  // namespace Rabbids
