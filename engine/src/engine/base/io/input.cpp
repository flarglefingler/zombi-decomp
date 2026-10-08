#include "io/input.h"

namespace io {

namespace {
Input g_input;     // this frame's
Input g_previous;  // the last frame's, for the just-pressed and just-released tests
}

void set(const Input& input) {
    g_previous = g_input;
    g_input = input;
}

const Input& current() { return g_input; }
const Input& previous() { return g_previous; }

i64 IO_KeyboardKeyPressed(i64 virtualKey) { return g_input.vk[size_t(virtualKey) & 255] ? 1 : 0; }

i64 IO_MouseButtonPressed(i64 buttonMask) { return (g_input.mouseButtons & u32(buttonMask)) != 0 ? 1 : 0; }

void IO_MouseMove(core::Vec3* move) { *move = {g_input.mouseX, g_input.mouseY, 0.0f}; }

i64 IO_KeyboardKeyJustPressed(i64 virtualKey) {
    const size_t k = size_t(virtualKey) & 255;
    return g_input.vk[k] && !g_previous.vk[k] ? 1 : 0;
}

i64 IO_KeyboardKeyJustReleased(i64 virtualKey) {
    const size_t k = size_t(virtualKey) & 255;
    return !g_input.vk[k] && g_previous.vk[k] ? 1 : 0;
}

i64 IO_MouseButtonJustPressed(i64 buttonMask) {
    const u32 m = u32(buttonMask);
    return (g_input.mouseButtons & m) != 0 && (g_previous.mouseButtons & m) == 0 ? 1 : 0;
}

i64 IO_MouseButtonJustReleased(i64 buttonMask) {
    const u32 m = u32(buttonMask);
    return (g_input.mouseButtons & m) == 0 && (g_previous.mouseButtons & m) != 0 ? 1 : 0;
}

}  // namespace io
