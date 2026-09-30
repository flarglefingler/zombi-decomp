#pragma once

#include <array>

#include "core/math.h"

// IO: the input the game reads this frame, which the platform (or a scripted input) sets before
// the frame, and the IO_* natives that read it (abi/ai_function_table.h). The game reads the
// keyboard by Windows virtual key; the platform maps its key codes to them.
namespace io {

struct Input {
    std::array<bool, 256> vk{};  // Windows virtual-key states
    u32 mouseButtons = 0;        // bit 0 left, 1 right, 2 middle, 3 and 4 the side buttons
    f32 mouseX = 0, mouseY = 0;  // the mouse's move since the last frame, in counts (x right, y down)
};

// This frame's input.
void set(const Input& input);

// The natives.
i64 IO_KeyboardKeyPressed(i64 virtualKey);  // 0x6BDD80 -> 0xBB6F20
i64 IO_MouseButtonPressed(i64 buttonMask);  // 0x6BE0A0 -> 0x45F0F0
void IO_MouseMove(core::Vec3* move);         // 0x6BE180 -> 0x45EA20

}  // namespace io
