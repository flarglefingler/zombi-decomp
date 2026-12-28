#include "Input/Input.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

// The input the game reads each frame, in three parts, in this order:
//   The IO natives     the keyboard and mouse natives (IO_KeyboardKeyPressed ... IO_MouseButtonJustReleased) over
//                      this frame's and the last frame's input, and the cursor's normalised position.
//   The last device    [I] T356: whether the keyboard or the pad was used last (lastDeviceUpdate).
//   The pad interface  PadInterface, LyN's view of the XInput pads for the gamecode (Abi/Input.h).
// Was: Input.cpp (the natives), LastDevice.cpp (the last device), Pad.cpp (PadInterface).
// Docs: docs/player.md, docs/deviations.md T155 and T356.

namespace LyN::Input {

namespace {

Input g_input;          // this frame's
Input g_previousInput;  // the last frame's, for the just-pressed and just-released tests
LastDevice g_lastDevice = LastDevice::None;

// The keyboard is read by Windows virtual key; the table holds 256
constexpr size_t kVirtualKeyMask = 255;

// The mouse natives' masks that are not buttons but the wheel's two directions (0x45F0F0, 0x45EF90, 0x45F040)
constexpr i64 kMouseMaskWheelUp = 8;
constexpr i64 kMouseMaskWheelDown = 0x10;

// XInputGetState's four user indices (0x54F850, 0x5677A0)
constexpr size_t kXInputUserCount = 4;

// A pad button counts as held at the XInput pad's threshold, triggers included (0x5681D0: 30)
constexpr u8 kPadHeldThreshold = 30;

// The XInput pad's own dead zones, which 0x567110 sets: 7849 / 32768 the left stick, 8689 / 32768 the right
constexpr i32 kLeftStickDeadZone = 7849;
constexpr i32 kRightStickDeadZone = 8689;

// A stick axis is a signed 16-bit value; the game's axis is that over 32768 (0x56E360 / 0x56F610)
constexpr f32 kStickAxisRange = 32768.0f;

// The stick index padStick reads as the triggers (right, left)
constexpr i32 kTriggerStick = 2;

// A trigger's range, 0..255 (0x567340)
constexpr f32 kTriggerRange = 255.0f;

// What a pressed XInput button reads as in Gear (0x567340): 255, and 0 released
constexpr u8 kPadButtonDown = 255;

// The rumble motors' strength and the duration's unit (0xBB7CE0): 0..65535 and milliseconds
constexpr f32 kRumbleStrengthRange = 65535.0f;
constexpr f32 kMillisecondsPerSecond = 1000.0f;

// LyN's single-bit pad button masks (the masks io::Interface's padHeld... take; 0xBB6F60) and the XInput bit each one
// reads (0x567340). Mask 0x10000 is Gear button 9, absent from XInput; Back is Gear button 20 for a device of type 3.
constexpr u32 kPadMaskA = 0x1;                 // A
constexpr u32 kPadMaskB = 0x2;                 // B
constexpr u32 kPadMaskX = 0x4;                 // X
constexpr u32 kPadMaskY = 0x8;                 // Y
constexpr u32 kPadMaskLeftShoulder = 0x10;     // LB
constexpr u32 kPadMaskRightShoulder = 0x20;    // RB
constexpr u32 kPadMaskLeftTrigger = 0x40;      // the left trigger: its 0..255 value
constexpr u32 kPadMaskRightTrigger = 0x80;     // the right trigger: its 0..255 value
constexpr u32 kPadMaskBack = 0x100;            // Back
constexpr u32 kPadMaskStart = 0x200;           // Start
constexpr u32 kPadMaskLeftStick = 0x400;       // left stick click
constexpr u32 kPadMaskRightStick = 0x800;      // right stick click
constexpr u32 kPadMaskDpadUp = 0x1000;         // D-pad up
constexpr u32 kPadMaskDpadRight = 0x2000;      // D-pad right
constexpr u32 kPadMaskDpadDown = 0x4000;       // D-pad down
constexpr u32 kPadMaskDpadLeft = 0x8000;       // D-pad left

// The XInput button bits each mask reads (XINPUT_GAMEPAD_*)
constexpr u16 kXInputButtonA = 0x1000;
constexpr u16 kXInputButtonB = 0x2000;
constexpr u16 kXInputButtonX = 0x4000;
constexpr u16 kXInputButtonY = 0x8000;
constexpr u16 kXInputLeftShoulder = 0x0100;
constexpr u16 kXInputRightShoulder = 0x0200;
constexpr u16 kXInputBack = 0x0020;
constexpr u16 kXInputStart = 0x0010;
constexpr u16 kXInputLeftThumb = 0x0040;
constexpr u16 kXInputRightThumb = 0x0080;
constexpr u16 kXInputDpadUp = 0x0001;
constexpr u16 kXInputDpadRight = 0x0008;
constexpr u16 kXInputDpadDown = 0x0002;
constexpr u16 kXInputDpadLeft = 0x0004;

}  // namespace

void pointerInWindow(f32 cursorX, f32 cursorY, i32 windowWidth, i32 windowHeight, f32& x, f32& y) {
    y = 0;  // the original's `x = y = 0` stores y first
    x = 0;
    if (windowWidth <= 0 || windowHeight <= 0) return;

    // 0x45EE70: DAT_00D30098 = H / 9 << 4, DAT_00D3009C = (W >> 4) * 9, each kept within the window
    const i32 width = std::min((windowHeight / 9) * 16, windowWidth);
    const i32 height = std::min((windowWidth >> 4) * 9, windowHeight);
    if (width <= 0 || height <= 0) return;

    // 0x45EB30: (cursor - ((window - rectangle) >> 1)) / rectangle
    x = (cursorX - f32((windowWidth - width) >> 1)) / f32(width);
    y = (cursorY - f32((windowHeight - height) >> 1)) / f32(height);
}

void set(const Input& input) {
    g_previousInput = g_input;
    g_input = input;
    lastDeviceUpdate(g_previousInput, g_input);  // [I] T356
}

const Input& current() { return g_input; }
const Input& previous() { return g_previousInput; }

i64 IO_KeyboardKeyPressed(i64 virtualKey) { return g_input.vk[size_t(virtualKey) & kVirtualKeyMask] ? 1 : 0; }

i64 IO_MouseButtonPressed(i64 buttonMask) {
    // 0x45F0F0: 8 the wheel up, 16 down, else the buttons
    if (buttonMask == kMouseMaskWheelUp) return 0 < g_input.wheel ? 1 : 0;
    if (buttonMask == kMouseMaskWheelDown) return g_input.wheel < 0 ? 1 : 0;

    return (g_input.mouseButtons & u32(buttonMask)) != 0 ? 1 : 0;
}

void IO_MouseMove(Gear::Vec3* move) { *move = {g_input.mouseX, g_input.mouseY, 0.0f}; }

i64 IO_KeyboardKeyJustPressed(i64 virtualKey) {
    const size_t key = size_t(virtualKey) & kVirtualKeyMask;

    return g_input.vk[key] && !g_previousInput.vk[key] ? 1 : 0;
}

i64 IO_KeyboardKeyJustReleased(i64 virtualKey) {
    const size_t key = size_t(virtualKey) & kVirtualKeyMask;

    return !g_input.vk[key] && g_previousInput.vk[key] ? 1 : 0;
}

namespace {
// 0xD92838: the last poll's wheel move less this one's (0x45EEE0)
i32 wheelChange() { return g_previousInput.wheel - g_input.wheel; }
}  // namespace

i64 IO_MouseButtonJustPressed(i64 buttonMask) {
    // 0x45EF90: 8, this frame's move up and above the last's (the change negative); 16 the other way
    if (buttonMask == kMouseMaskWheelUp) return 0 < g_input.wheel && wheelChange() < 0 ? 1 : 0;
    if (buttonMask == kMouseMaskWheelDown) return g_input.wheel < 0 && 0 < wheelChange() ? 1 : 0;

    const u32 buttons = u32(buttonMask);

    return (g_input.mouseButtons & buttons) != 0 && (g_previousInput.mouseButtons & buttons) == 0 ? 1 : 0;
}

i64 IO_MouseButtonJustReleased(i64 buttonMask) {
    // 0x45F040: 8, no move this frame after a move up (the change positive); 16 after a move down
    if (buttonMask == kMouseMaskWheelUp) return g_input.wheel == 0 && 0 < wheelChange() ? 1 : 0;
    if (buttonMask == kMouseMaskWheelDown) return g_input.wheel == 0 && wheelChange() < 0 ? 1 : 0;

    const u32 buttons = u32(buttonMask);

    return (g_input.mouseButtons & buttons) == 0 && (g_previousInput.mouseButtons & buttons) != 0 ? 1 : 0;
}

namespace {

// A key newly down, a mouse button newly down, the wheel moving or the mouse moving
bool keyboardActivity(const Input& before, const Input& now) {
    for (size_t key = 0; key < now.vk.size(); key++)
        if (now.vk[key] && !before.vk[key]) return true;

    return (now.mouseButtons & ~before.mouseButtons) != 0 || now.wheel != 0 || now.mouseX != 0 || now.mouseY != 0;
}

bool stickMoved(i16 nowX, i16 nowY, i16 beforeX, i16 beforeY, i32 stick) {
    // moved: out of the XInput pad's own dead zone on either axis (7849 / 32768 the left stick, 8689 the
    // right, set by 0x567110) and different from the last frame's. [I] The game itself has no such test:
    // the exe clears these dead zones when the pad registers (0xB82590, docs/player.md), so this one only
    // keeps a resting stick's drift from taking the device
    const i32 deadZone = stick == 0 ? kLeftStickDeadZone : kRightStickDeadZone;
    const bool outOfDeadZone = std::abs(i32(nowX)) >= deadZone || std::abs(i32(nowY)) >= deadZone;

    return outOfDeadZone && (nowX != beforeX || nowY != beforeY);
}

bool padActivity(const Input& before, const Input& now) {
    for (size_t user = 0; user < kXInputUserCount; user++) {
        const ::io::XInputPad& pad = now.pads[user];
        const ::io::XInputPad& beforePad = before.pads[user];
        if (!pad.connected) continue;
        if (!beforePad.connected) return true;  // a pad plugged in: the pad is the device at hand
        if (pad.buttons & ~beforePad.buttons) return true;
        if (pad.leftTrigger >= kPadHeldThreshold && pad.leftTrigger != beforePad.leftTrigger) return true;
        if (pad.rightTrigger >= kPadHeldThreshold && pad.rightTrigger != beforePad.rightTrigger) return true;
        if (stickMoved(pad.thumbLX, pad.thumbLY, beforePad.thumbLX, beforePad.thumbLY, 0)) return true;
        if (stickMoved(pad.thumbRX, pad.thumbRY, beforePad.thumbRX, beforePad.thumbRY, 1)) return true;
    }

    return false;
}

}  // namespace

void lastDeviceUpdate(const Input& before, const Input& now) {
    if (!now.windowActive) return;

#ifdef ZD_VR
    // In a headset the mouse is the right controller's laser: the prompts stay the pad's
    if (now.hands.eyes) {
        g_lastDevice = LastDevice::Pad;
        return;
    }
#endif

    // Both in one frame: the pad (a mouse's tiny moves are noise next to a stick or a button)
    if (padActivity(before, now))
        g_lastDevice = LastDevice::Pad;
    else if (keyboardActivity(before, now))
        g_lastDevice = LastDevice::Keyboard;
}

LastDevice lastDevice() { return g_lastDevice; }
void lastDeviceReset() { g_lastDevice = LastDevice::None; }

namespace {

// The pad's state, or null when the index is not one of the four users or the pad is not connected
const ::io::XInputPad* connectedPad(const Input& input, i32 pad) {
    if (pad < 0 || pad >= i32(kXInputUserCount) || !input.pads[pad].connected) return nullptr;

    return &input.pads[pad];
}

// 0x567340: the XInput buttons become Gear values 0 or 255; triggers retain their 0..255 value.
// 0xBB6F60 maps LyN's single-bit masks to those values. Mask 0x10000 is Gear button 9, absent
// from XInput; Back is its Gear button 20 for a device of type 3.
u8 buttonValue(const ::io::XInputPad* pad, u32 mask) {
    if (!pad) return 0;

    u16 bit = 0;
    switch (mask) {
        case kPadMaskA:
            bit = kXInputButtonA;
            break;
        case kPadMaskB:
            bit = kXInputButtonB;
            break;
        case kPadMaskX:
            bit = kXInputButtonX;
            break;
        case kPadMaskY:
            bit = kXInputButtonY;
            break;
        case kPadMaskLeftShoulder:
            bit = kXInputLeftShoulder;
            break;
        case kPadMaskRightShoulder:
            bit = kXInputRightShoulder;
            break;
        case kPadMaskLeftTrigger:
            return pad->leftTrigger;
        case kPadMaskRightTrigger:
            return pad->rightTrigger;
        case kPadMaskBack:
            bit = kXInputBack;
            break;
        case kPadMaskStart:
            bit = kXInputStart;
            break;
        case kPadMaskLeftStick:
            bit = kXInputLeftThumb;
            break;
        case kPadMaskRightStick:
            bit = kXInputRightThumb;
            break;
        case kPadMaskDpadUp:
            bit = kXInputDpadUp;
            break;
        case kPadMaskDpadRight:
            bit = kXInputDpadRight;
            break;
        case kPadMaskDpadDown:
            bit = kXInputDpadDown;
            break;
        case kPadMaskDpadLeft:
            bit = kXInputDpadLeft;
            break;
        default:
            return 0;
    }

    return (pad->buttons & bit) ? kPadButtonDown : 0;
}

bool padButtonHeld(const Input& input, i32 pad, u32 mask) {
    // 0x5681D0: the XInput pad's threshold is 30, including the triggers.
    return buttonValue(connectedPad(input, pad), mask) >= kPadHeldThreshold;
}

f32 stickAxis(i16 thumb) {
    // 0x56E360 / 0x56F610 with the XInput pad's per-axis dead zone and saturation as the game
    // leaves them: 0x567110 sets 7849 / 32768 (left) and 8689 / 32768 (right), but the pad
    // wrapper made when the device registers (0xB82590, the listener 0x552F00 calls) sets both
    // sticks' dead zone to (0, 0) through the pad's vt+0x74 (0x568330) and the saturation to
    // (1, 1) through vt+0x84 (0x568370). So an axis is sThumb / 32768, and the dead zone is the
    // io interface's radial threshold (0xBB3830, in PadInterface::padStick). The saturation
    // is 1; sThumb / 32768 never passes it except at -32768, already exactly -1.
    return std::clamp(f32(thumb) / kStickAxisRange, -1.0f, 1.0f);
}

}  // namespace

i32 PadInterface::xboxPadIndex() const {
    // io::Interface vt+0x20 -> 0xBA09D0 checks pad 0.
    return padExists(0) ? 0 : -1;
}

void PadInterface::mousePosition(Gear::Vec3* out) const { *out = {current().pointerX, current().pointerY, 0}; }

bool PadInterface::padExists(i32 pad) const { return connectedPad(current(), pad) != nullptr; }

void PadInterface::padStick(Gear::Vec3* out, i32 pad, i32 stick) const {
    *out = {};

    const ::io::XInputPad* padState = connectedPad(current(), pad);
    if (!padState) return;

    if (stick == kTriggerStick) {
        // 0xBB7940: stick 2 exposes (right trigger, left trigger), scaled by 255.
        *out = {f32(padState->rightTrigger) / kTriggerRange, f32(padState->leftTrigger) / kTriggerRange, 0};

        return;
    }

    if (stick != 0 && stick != 1) return;

    f32 x = stickAxis(stick == 0 ? padState->thumbLX : padState->thumbRX);
    f32 y = stickAxis(stick == 0 ? padState->thumbLY : padState->thumbRY);

    // 0xBB7940: radial dead zone is zero; only vectors longer than one are scaled to one.
    f32 length = std::sqrt(x * x + y * y);
    if (length > 1.0f) {
        x /= length;
        y /= length;
    }

    // io vt+0x30 (0xBB4260, the call the gamecode makes) then passes the vector through 0xBB3830
    // with the interface's threshold (+4: 0.1 from 0xBA0790 until the universe's reset sets it to
    // m_ControlTweaks_DeadZonesPercentage, 0.015): a shorter vector reads 0, a longer one is
    // rescaled to start from the threshold, (length - t) / ((1 - t) * length), one at most.
    length = std::sqrt(x * x + y * y);  // 0xBB4BF0
    if (deadZone_ > length) {
        x = 0.0f;
        y = 0.0f;
    } else if (length <= 1.0f) {
        const f32 scale = (length - deadZone_) / ((1.0f - deadZone_) * length);
        x *= scale;
        y *= scale;
    } else {
        x /= length;
        y /= length;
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

bool PadInterface::padHeld(i32 pad, u32 mask) const { return padButtonHeld(current(), pad, mask); }

bool PadInterface::padJustPressed(i32 pad, u32 mask) const {
    return padButtonHeld(current(), pad, mask) && !padButtonHeld(previous(), pad, mask);
}

bool PadInterface::padJustReleased(i32 pad, u32 mask) const {
    return !padButtonHeld(current(), pad, mask) && padButtonHeld(previous(), pad, mask);
}

bool PadInterface::windowActive() const { return current().windowActive; }

void PadInterface::padVibrate(i32 pad, i32 motor, f32 force, f32 duration) {
    if (!rumble_ || !padExists(pad) || (motor != 0 && motor != 1)) return;

    // io vt+0xBC -> 0xBB5150 -> 0xBC6820 -> 0xBB7CE0: the exe uses x87 fistp with the
    // truncate rounding mode for strength * 65535 and seconds * 1000. SDL owns the stop timer.
    const u16 strength = u16(std::clamp(force, 0.0f, 1.0f) * kRumbleStrengthRange);
    const u32 milliseconds = u32(std::max(duration, 0.0f) * kMillisecondsPerSecond);
    rumble_(pad, motor == 0 ? strength : 0, motor == 1 ? strength : 0, milliseconds);
}

}  // namespace LyN::Input
