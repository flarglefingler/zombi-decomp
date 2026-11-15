#include "io/pad.h"

#include <algorithm>
#include <cmath>

#include "io/input.h"
#include "io/last_device.h"

namespace io {
namespace {

const XInputPad* state(const Input& in, i32 pad) {
    if (pad < 0 || pad >= 4 || !in.pads[pad].connected) return nullptr;
    return &in.pads[pad];
}

// 0x567340: the XInput buttons become Gear values 0 or 255; triggers retain their 0..255 value.
// 0xBB6F60 maps LyN's single-bit masks to those values. Mask 0x10000 is Gear button 9, absent
// from XInput; Back is its Gear button 20 for a device of type 3.
u8 value(const XInputPad* p, u32 mask) {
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
    // io interface's radial threshold (0xBB3830, in PadInterface::zd_PadStick). The saturation
    // is 1; sThumb / 32768 never passes it except at -32768, already exactly -1.
    return std::clamp(f32(v) / 32768.0f, -1.0f, 1.0f);
}

}  // namespace

i32 PadInterface::zd_XboxPadIndex() const {
    // io::Interface vt+0x20 -> 0xBA09D0 checks pad 0.
    return zd_PadExists(0) ? 0 : -1;
}

void PadInterface::zd_MousePosition(core::Vec3* out) const { *out = {current().pointerX, current().pointerY, 0}; }

bool PadInterface::zd_PadExists(i32 pad) const { return state(current(), pad) != nullptr; }

void PadInterface::zd_PadStick(core::Vec3* out, i32 pad, i32 stick) const {
    *out = {};
    const XInputPad* p = state(current(), pad);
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

bool PadInterface::zd_PadLastUsed(i32 pad) const {
    // [I] T356: a connected pad is the device in hand until the keyboard or the mouse is used
    return zd_PadExists(pad) && zd_LastDevice() != LastDevice::Keyboard;
}

bool PadInterface::zd_PadInUse(i32 pad) const {
    // [I] 0xBB81F0 tests Gear's device and player-slot registrations. The host assigns the first
    // connected SDL pad to XInput slot 0, the game's campaign player slot.
    return zd_PadExists(pad);
}

bool PadInterface::zd_PadHeld(i32 pad, u32 mask) const { return held(current(), pad, mask); }
bool PadInterface::zd_PadJustPressed(i32 pad, u32 mask) const {
    return held(current(), pad, mask) && !held(previous(), pad, mask);
}

bool PadInterface::zd_PadJustReleased(i32 pad, u32 mask) const {
    return !held(current(), pad, mask) && held(previous(), pad, mask);
}

bool PadInterface::zd_WindowActive() const { return current().windowActive; }

void PadInterface::zd_PadVibrate(i32 pad, i32 motor, f32 force, f32 duration) {
    if (!rumble_ || !zd_PadExists(pad) || (motor != 0 && motor != 1)) return;

    // io vt+0xBC -> 0xBB5150 -> 0xBC6820 -> 0xBB7CE0: the exe uses x87 fistp with the
    // truncate rounding mode for strength * 65535 and seconds * 1000. SDL owns the stop timer.
    const u16 strength = u16(std::clamp(force, 0.0f, 1.0f) * 65535.0f);
    const u32 ms = u32(std::max(duration, 0.0f) * 1000.0f);
    rumble_(pad, motor == 0 ? strength : 0, motor == 1 ? strength : 0, ms);
}

}  // namespace io
