#include "io/last_device.h"

#include <cmath>

#include "io/pad.h"

namespace io {
namespace {

LastDevice g_last = LastDevice::None;

// A trigger counts as pressed at the XInput pad's threshold (0x5681D0: 30)
constexpr u8 kTriggerThreshold = 30;

bool keyboardActivity(const Input& before, const Input& now) {
    for (size_t k = 0; k < now.vk.size(); k++)
        if (now.vk[k] && !before.vk[k]) return true;
    return (now.mouseButtons & ~before.mouseButtons) != 0 || now.wheel != 0 || now.mouseX != 0 ||
           now.mouseY != 0;
}

bool stickMoved(i16 nowX, i16 nowY, i16 beforeX, i16 beforeY, i32 stick) {
    // moved: out of its dead zone on either axis (0x56E360) and different from the last frame's
    const bool out = padAxis(nowX, stick) != 0.0f || padAxis(nowY, stick) != 0.0f;
    return out && (nowX != beforeX || nowY != beforeY);
}

bool padActivity(const Input& before, const Input& now) {
    for (size_t i = 0; i < 4; i++) {
        const XInputPad& p = now.pads[i];
        const XInputPad& q = before.pads[i];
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

void zd_LastDeviceUpdate(const Input& before, const Input& now) {
    if (!now.windowActive) return;
    // Both in one frame: the pad (a mouse's tiny moves are noise next to a stick or a button)
    if (padActivity(before, now)) g_last = LastDevice::Pad;
    else if (keyboardActivity(before, now)) g_last = LastDevice::Keyboard;
}

LastDevice zd_LastDevice() { return g_last; }
void zd_LastDeviceReset() { g_last = LastDevice::None; }

}  // namespace io
