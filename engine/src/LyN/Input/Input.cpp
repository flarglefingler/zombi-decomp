#include "Input/Input.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

// Input (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Input.cpp                          (no class of its own)
//   LastDevice.cpp                     (no class of its own)
//   Pad.cpp                            (no class of its own)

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

namespace {

LastDevice g_last = LastDevice::None;

// A trigger counts as pressed at the XInput pad's threshold (0x5681D0: 30)
constexpr u8 kTriggerThreshold = 30;

bool keyboardActivity(const Input& before, const Input& now) {
    for (size_t k = 0; k < now.vk.size(); k++)
        if (now.vk[k] && !before.vk[k]) return true;
    return (now.mouseButtons & ~before.mouseButtons) != 0 || now.wheel != 0 || now.mouseX != 0 || now.mouseY != 0;
}

bool stickMoved(i16 nowX, i16 nowY, i16 beforeX, i16 beforeY, i32 stick) {
    // moved: out of the XInput pad's own dead zone on either axis (7849 / 32768 the left stick, 8689 the
    // right, set by 0x567110) and different from the last frame's. [I] The game itself has no such test:
    // the exe clears these dead zones when the pad registers (0xB82590, docs/player.md), so this one only
    // keeps a resting stick's drift from taking the device
    const i32 dead = stick == 0 ? 7849 : 8689;
    const bool out = std::abs(i32(nowX)) >= dead || std::abs(i32(nowY)) >= dead;

    return out && (nowX != beforeX || nowY != beforeY);
}

bool padActivity(const Input& before, const Input& now) {
    for (size_t i = 0; i < 4; i++) {
        const ::io::XInputPad& p = now.pads[i];
        const ::io::XInputPad& q = before.pads[i];
        if (!p.connected) continue;
        if (!q.connected) return true;  // a pad plugged in: the pad is the device at hand
        if (p.buttons & ~q.buttons) return true;
        if (p.leftTrigger >= kTriggerThreshold && p.leftTrigger != q.leftTrigger) return true;
        if (p.rightTrigger >= kTriggerThreshold && p.rightTrigger != q.rightTrigger) return true;
        if (stickMoved(p.thumbLX, p.thumbLY, q.thumbLX, q.thumbLY, 0)) return true;
        if (stickMoved(p.thumbRX, p.thumbRY, q.thumbRX, q.thumbRY, 1)) return true;
    }

    return false;
}

}  // namespace

void lastDeviceUpdate(const Input& before, const Input& now) {
    if (!now.windowActive) return;

    // Both in one frame: the pad (a mouse's tiny moves are noise next to a stick or a button)
    if (padActivity(before, now))
        g_last = LastDevice::Pad;
    else if (keyboardActivity(before, now))
        g_last = LastDevice::Keyboard;
}

LastDevice lastDevice() { return g_last; }
void lastDeviceReset() { g_last = LastDevice::None; }

namespace {

const ::io::XInputPad* state(const Input& in, i32 pad) {
    if (pad < 0 || pad >= 4 || !in.pads[pad].connected) return nullptr;
    return &in.pads[pad];
}

// 0x567340: the XInput buttons become Gear values 0 or 255; triggers retain their 0..255 value.
// 0xBB6F60 maps LyN's single-bit masks to those values. Mask 0x10000 is Gear button 9, absent
// from XInput; Back is its Gear button 20 for a device of type 3.
u8 value(const ::io::XInputPad* p, u32 mask) {
    if (!p) return 0;
    u16 bit = 0;

    switch (mask) {
        case 0x1:
            bit = 0x1000;
            break;  // A
        case 0x2:
            bit = 0x2000;
            break;  // B
        case 0x4:
            bit = 0x4000;
            break;  // X
        case 0x8:
            bit = 0x8000;
            break;  // Y
        case 0x10:
            bit = 0x0100;
            break; // LB
        case 0x20:
            bit = 0x0200;
            break; // RB
        case 0x40:
            return p->leftTrigger;
        case 0x80:
            return p->rightTrigger;
        case 0x100:
            bit = 0x0020;
            break; // Back
        case 0x200:
            bit = 0x0010;
            break; // Start
        case 0x400:
            bit = 0x0040;
            break; // left stick click
        case 0x800:
            bit = 0x0080;
            break; // right stick click
        case 0x1000:
            bit = 0x0001;
            break; // D-pad up
        case 0x2000:
            bit = 0x0008;
            break; // D-pad right
        case 0x4000:
            bit = 0x0002;
            break; // D-pad down
        case 0x8000:
            bit = 0x0004;
            break; // D-pad left
        default:
            return 0;
    }

    return (p->buttons & bit) ? 255 : 0;
}

bool held(const Input& in, i32 pad, u32 mask) {
    // 0x5681D0: the XInput pad's threshold is 30, including the triggers.
    return value(state(in, pad), mask) >= 30;
}

f32 axis(i16 v) {
    // 0x56E360 / 0x56F610 with the XInput pad's per-axis dead zone and saturation as the game
    // leaves them: 0x567110 sets 7849 / 32768 (left) and 8689 / 32768 (right), but the pad
    // wrapper made when the device registers (0xB82590, the listener 0x552F00 calls) sets both
    // sticks' dead zone to (0, 0) through the pad's vt+0x74 (0x568330) and the saturation to
    // (1, 1) through vt+0x84 (0x568370). So an axis is sThumb / 32768, and the dead zone is the
    // io interface's radial threshold (0xBB3830, in PadInterface::padStick). The saturation
    // is 1; sThumb / 32768 never passes it except at -32768, already exactly -1.
    return std::clamp(f32(v) / 32768.0f, -1.0f, 1.0f);
}

}  // namespace

i32 PadInterface::xboxPadIndex() const {
    // io::Interface vt+0x20 -> 0xBA09D0 checks pad 0.
    return padExists(0) ? 0 : -1;
}

void PadInterface::mousePosition(Gear::Vec3* out) const { *out = {current().pointerX, current().pointerY, 0}; }

bool PadInterface::padExists(i32 pad) const { return state(current(), pad) != nullptr; }

void PadInterface::padStick(Gear::Vec3* out, i32 pad, i32 stick) const {
    *out = {};
    const ::io::XInputPad* p = state(current(), pad);
    if (!p) return;
    if (stick == 2) {
        // 0xBB7940: stick 2 exposes (right trigger, left trigger), scaled by 255.
        *out = {f32(p->rightTrigger) / 255.0f, f32(p->leftTrigger) / 255.0f, 0};
        return;
    }

    if (stick != 0 && stick != 1) return;
    f32 x = axis(stick == 0 ? p->thumbLX : p->thumbRX);
    f32 y = axis(stick == 0 ? p->thumbLY : p->thumbRY);

    // 0xBB7940: radial dead zone is zero; only vectors longer than one are scaled to one.
    f32 length = std::sqrt(x * x + y * y);
    if (length > 1.0f) x /= length, y /= length;

    // io vt+0x30 (0xBB4260, the call the gamecode makes) then passes the vector through 0xBB3830
    // with the interface's threshold (+4: 0.1 from 0xBA0790 until the universe's reset sets it to
    // m_ControlTweaks_DeadZonesPercentage, 0.015): a shorter vector reads 0, a longer one is
    // rescaled to start from the threshold, (length - t) / ((1 - t) * length), one at most.
    length = std::sqrt(x * x + y * y);  // 0xBB4BF0
    if (deadZone_ > length) {
        x = y = 0.0f;
    } else if (length <= 1.0f) {
        const f32 scale = (length - deadZone_) / ((1.0f - deadZone_) * length);
        x *= scale, y *= scale;
    } else {
        x /= length, y /= length;
    }

    *out = {x, y, 0};
}

bool PadInterface::padLastUsed(i32 pad) const {
    // [I] T356: a connected pad is the device in hand until the keyboard or the mouse is used
    return padExists(pad) && lastDevice() != LastDevice::Keyboard;
}

bool PadInterface::padInUse(i32 pad) const {
    // [I] 0xBB81F0 tests Gear's device and player-slot registrations. The host assigns the first
    // connected SDL pad to XInput slot 0, the game's campaign player slot.
    return padExists(pad);
}

bool PadInterface::padHeld(i32 pad, u32 mask) const { return held(current(), pad, mask); }
bool PadInterface::padJustPressed(i32 pad, u32 mask) const {
    return held(current(), pad, mask) && !held(previous(), pad, mask);
}

bool PadInterface::padJustReleased(i32 pad, u32 mask) const {
    return !held(current(), pad, mask) && held(previous(), pad, mask);
}

bool PadInterface::windowActive() const { return current().windowActive; }

void PadInterface::padVibrate(i32 pad, i32 motor, f32 force, f32 duration) {
    if (!rumble_ || !padExists(pad) || (motor != 0 && motor != 1)) return;

    // io vt+0xBC -> 0xBB5150 -> 0xBC6820 -> 0xBB7CE0: the exe uses x87 fistp with the
    // truncate rounding mode for strength * 65535 and seconds * 1000. SDL owns the stop timer.
    const u16 strength = u16(std::clamp(force, 0.0f, 1.0f) * 65535.0f);
    const u32 ms = u32(std::max(duration, 0.0f) * 1000.0f);
    rumble_(pad, motor == 0 ? strength : 0, motor == 1 ? strength : 0, ms);
}

}  // namespace LyN::Input
