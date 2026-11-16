#pragma once

#include <array>

#include "Abi/Input.h"
#include "Gear/Math/Math.h"

// IO: the input the game reads this frame, which the platform (or a scripted input) sets before
// the frame, and the IO_* natives that read it (Abi/AiFunctionTable.h). The game reads the
// keyboard by Windows virtual key; the platform maps its key codes to them.
namespace LyN::Input {

struct Input {
    std::array<bool, 256> vk{};  // Windows virtual-key states
    u32 mouseButtons = 0;        // bit 0 left, 1 right, 2 middle (masks 8 and 16 are the wheel's below)
    f32 mouseX = 0, mouseY = 0;  // the mouse's move since the last frame, in counts (x right, y down)

    // the pointer normalised to the 16:9 rectangle centred in the window (0x45EB30, io vt+0xB8; the host's app.mm)
    f32 pointerX = 0, pointerY = 0;

    // The wheel's move this frame (DirectInput's lZ: 120 a notch, up positive), which the exe's mouse
    // "buttons" 8 (up) and 16 (down) read (0x45F0F0, 0x45EF90, 0x45F040; the poll 0x45EEE0 keeps it
    // at 0xD92834 and the change, the last poll's less this one, at 0xD92838)
    i32 wheel = 0;
    ::io::XInputPad pads[4];           // XInputGetState's four user indices (0x54F850, 0x5677A0)
    bool windowActive = true;    // GetActiveWindow == the game's display (0x10001A80)
};

// The cursor (client pixels, or points on a Retina display, with their own window size) as the IO's
// pointer: normalised to the 16:9 rectangle centred in the window (0x45EE70 sizes it, 0x45EB30 reads it):
// the width (height / 9) x 16 and the height (width / 16) x 9 in integers, each kept within the window,
// its origin half the leftover rounded down (which can differ by a pixel from the game's viewport,
// 0x48D2D0, rounded to the nearest). A cursor in a bar reads below 0 or above 1; a window with no
// rectangle reads 0.
void pointerInWindow(f32 cursorX, f32 cursorY, i32 windowWidth, i32 windowHeight, f32& x, f32& y);

// This frame's input (the last frame's kept for the edge tests).
void set(const Input& input);
const Input& current();
const Input& previous();

// The natives.
i64 IO_KeyboardKeyPressed(i64 virtualKey);  // 0x6BDD80 -> 0xBB6F20

// A mask of 8: the wheel moved up this frame; 16: down (0x45F0F0); the others the buttons.
i64 IO_MouseButtonPressed(i64 buttonMask);  // 0x6BE0A0 -> 0x45F0F0
void IO_MouseMove(Gear::Vec3* move);         // 0x6BE180 -> 0x45EA20

// The edges: held this frame and not the last (just pressed), or the other way round (just
// released). The exe asks its input device (the keyboard's 0xBB6xxx, the mouse's 0x45EF90 /
// 0x45F040: DirectInput's per-button "pressed / released since the last poll", the device's vt+0x40
// and +8's vt+4); here the platform's input, frame to frame. The wheel's masks (8, 16) are the
// exe's own: just pressed when it moves that way more than the last frame (8: this frame's move
// positive and above the last's), just released when it stops (0x45EF90, 0x45F040).
i64 IO_KeyboardKeyJustPressed(i64 virtualKey);   // 582, 0x6BDC00
i64 IO_KeyboardKeyJustReleased(i64 virtualKey);  // 583, 0x6BDCC0
i64 IO_MouseButtonJustPressed(i64 buttonMask);   // 585, 0x6BDE40 -> 0x45EF90
i64 IO_MouseButtonJustReleased(i64 buttonMask);  // 586, 0x6BDF00 -> 0x45F040

}  // namespace LyN::Input
