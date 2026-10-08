#pragma once

#include <array>

#include "abi/io.h"
#include "core/math.h"

// IO: the input the game reads this frame, which the platform (or a scripted input) sets before
// the frame, and the IO_* natives that read it (abi/ai_function_table.h). The game reads the
// keyboard by Windows virtual key; the platform maps its key codes to them.
namespace io {

struct Input {
    std::array<bool, 256> vk{};  // Windows virtual-key states
    u32 mouseButtons = 0;        // bit 0 left, 1 right, 2 middle, 3 and 4 the side buttons
    f32 mouseX = 0, mouseY = 0;  // the mouse's move since the last frame, in counts (x right, y down)
    XInputPad pads[4];           // XInputGetState's four user indices (0x54F850, 0x5677A0)
    bool windowActive = true;    // GetActiveWindow == the game's display (0x10001A80)
};

// This frame's input (the last frame's kept for the edge tests).
void set(const Input& input);
const Input& current();
const Input& previous();

// The natives.
i64 IO_KeyboardKeyPressed(i64 virtualKey);  // 0x6BDD80 -> 0xBB6F20
i64 IO_MouseButtonPressed(i64 buttonMask);  // 0x6BE0A0 -> 0x45F0F0
void IO_MouseMove(core::Vec3* move);         // 0x6BE180 -> 0x45EA20
// The edges: held this frame and not the last (just pressed), or the other way round (just
// released). The exe asks its input device (the keyboard's 0xBB6xxx, the mouse's 0x45EF90 /
// 0x45F040: DirectInput's per-button "pressed / released since the last poll", the device's vt+0x40
// and +8's vt+4); here the platform's input, frame to frame.
i64 IO_KeyboardKeyJustPressed(i64 virtualKey);   // 582, 0x6BDC00
i64 IO_KeyboardKeyJustReleased(i64 virtualKey);  // 583, 0x6BDCC0
i64 IO_MouseButtonJustPressed(i64 buttonMask);   // 585, 0x6BDE40 -> 0x45EF90
i64 IO_MouseButtonJustReleased(i64 buttonMask);  // 586, 0x6BDF00 -> 0x45F040

}  // namespace io
