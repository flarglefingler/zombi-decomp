#include "io/input.h"

namespace io {

namespace {
Input g_input;
}

void set(const Input& input) { g_input = input; }

i64 IO_KeyboardKeyPressed(i64 virtualKey) { return g_input.vk[size_t(virtualKey) & 255] ? 1 : 0; }

i64 IO_MouseButtonPressed(i64 buttonMask) { return (g_input.mouseButtons & u32(buttonMask)) != 0 ? 1 : 0; }

void IO_MouseMove(core::Vec3* move) { *move = {g_input.mouseX, g_input.mouseY, 0.0f}; }

}  // namespace io
