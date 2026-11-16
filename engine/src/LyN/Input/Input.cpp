#include "Input/Input.h"

#include <algorithm>

#include "Input/LastDevice.h"

namespace LyN::Input {

void pointerInWindow(f32 cursorX, f32 cursorY, i32 windowWidth, i32 windowHeight, f32& x, f32& y) {
    x = y = 0;
    if (windowWidth <= 0 || windowHeight <= 0) return;

    // 0x45EE70: DAT_00D30098 = H / 9 << 4, DAT_00D3009C = (W >> 4) * 9, each kept within the window
    const i32 width = std::min((windowHeight / 9) * 16, windowWidth);
    const i32 height = std::min((windowWidth >> 4) * 9, windowHeight);
    if (width <= 0 || height <= 0) return;

    // 0x45EB30: (cursor - ((window - rectangle) >> 1)) / rectangle
    x = (cursorX - f32((windowWidth - width) >> 1)) / f32(width);
    y = (cursorY - f32((windowHeight - height) >> 1)) / f32(height);
}


namespace {
Input g_input;     // this frame's
Input g_previous;  // the last frame's, for the just-pressed and just-released tests
}  // namespace

void set(const Input& input) {
    g_previous = g_input;
    g_input = input;
    lastDeviceUpdate(g_previous, g_input);  // [I] T356
}

const Input& current() { return g_input; }
const Input& previous() { return g_previous; }

i64 IO_KeyboardKeyPressed(i64 virtualKey) { return g_input.vk[size_t(virtualKey) & 255] ? 1 : 0; }

i64 IO_MouseButtonPressed(i64 buttonMask) {
    // 0x45F0F0: 8 the wheel up, 16 down, else the buttons
    if (buttonMask == 8) return 0 < g_input.wheel ? 1 : 0;
    if (buttonMask == 0x10) return g_input.wheel < 0 ? 1 : 0;
    return (g_input.mouseButtons & u32(buttonMask)) != 0 ? 1 : 0;
}

void IO_MouseMove(Gear::Vec3* move) { *move = {g_input.mouseX, g_input.mouseY, 0.0f}; }

i64 IO_KeyboardKeyJustPressed(i64 virtualKey) {
    const size_t k = size_t(virtualKey) & 255;
    return g_input.vk[k] && !g_previous.vk[k] ? 1 : 0;
}

i64 IO_KeyboardKeyJustReleased(i64 virtualKey) {
    const size_t k = size_t(virtualKey) & 255;
    return !g_input.vk[k] && g_previous.vk[k] ? 1 : 0;
}

namespace {
// 0xD92838: the last poll's wheel move less this one's (0x45EEE0)
i32 wheelChange() { return g_previous.wheel - g_input.wheel; }
}  // namespace

i64 IO_MouseButtonJustPressed(i64 buttonMask) {
    // 0x45EF90: 8, this frame's move up and above the last's (the change negative); 16 the other way
    if (buttonMask == 8) return 0 < g_input.wheel && wheelChange() < 0 ? 1 : 0;
    if (buttonMask == 0x10) return g_input.wheel < 0 && 0 < wheelChange() ? 1 : 0;
    const u32 m = u32(buttonMask);

    return (g_input.mouseButtons & m) != 0 && (g_previous.mouseButtons & m) == 0 ? 1 : 0;
}

i64 IO_MouseButtonJustReleased(i64 buttonMask) {
    // 0x45F040: 8, no move this frame after a move up (the change positive); 16 after a move down
    if (buttonMask == 8) return g_input.wheel == 0 && 0 < wheelChange() ? 1 : 0;
    if (buttonMask == 0x10) return g_input.wheel == 0 && wheelChange() < 0 ? 1 : 0;
    const u32 m = u32(buttonMask);

    return (g_input.mouseButtons & m) == 0 && (g_previous.mouseButtons & m) != 0 ? 1 : 0;
}

}  // namespace LyN::Input
