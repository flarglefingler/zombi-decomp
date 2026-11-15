#pragma once

#include "gear/math.h"

// The pad half of the exe's io::Interface (vtable 0xD14768). The DLL obtains it from the
// interface registry, as it does the other engine interfaces. The host supplies XInput state;
// the engine applies Gear's button and axis rules before these LyN-facing methods read it.
namespace io {

struct XInputPad {
    bool connected = false;
    u32 packet = 0;
    u16 buttons = 0;
    u8 leftTrigger = 0, rightTrigger = 0;
    i16 thumbLX = 0, thumbLY = 0, thumbRX = 0, thumbRY = 0;
};

class Interface {
public:
    // vt+0x18 (0xBA0A00 on PC: -1): the GamePad's (DRC's) pad index; the PC build has none. The
    // views manager (0x102DF840, 0x102E0040) and the rumble (0x102BE490) test it.
    virtual i32 zd_DrcPadIndex() const = 0;

    // 0x10196F80 asks vt+0x20 for the Xbox pad's index (0xBA09D0: 0 if pad 0 exists, -1 if not).
    virtual i32 zd_XboxPadIndex() const = 0;

    // vt+0x24, 0xBB3EF0: the interface threshold (+4), initialised to 0.1 by 0xBA0790.
    virtual f32 zd_PadDeadZone() const = 0;

    // vt+0x28, 0xBB4D00: the same threshold (+4) set. The universe's reset (0x1018F7E0) sets it from its
    // m_ControlTweaks_DeadZonesPercentage (0.015 in the shipped data, not the 0.1 of the constructor)
    virtual void zd_PadDeadZoneSet(f32 zone) = 0;

    // vt+0x2C / +0x30: 0xBB4A00 and 0xBB4260 -> 0xBB7940.
    virtual bool zd_PadExists(i32 pad) const = 0;
    virtual void zd_PadStick(core::Vec3* out, i32 pad, i32 stick) const = 0;

    // vt+0x64: 0xBB4AB0 -> 0xBB81F0, whether the pad has its player-slot registration.
    virtual bool zd_PadInUse(i32 pad) const = 0;

    // [I] Not the exe's (T356): whether the pad is the device the player last used, which decides
    // the movies' glyph set while a pad is connected; true for a connected pad until the keyboard or
    // the mouse is used, and again once the pad is.
    virtual bool zd_PadLastUsed(i32 pad) const = 0;

    // vt+0xA0 / +0xA4 / +0xA8: 0xBB4960 / 0xBB4820 / 0xBB48C0, LyN button masks.
    virtual bool zd_PadHeld(i32 pad, u32 mask) const = 0;
    virtual bool zd_PadJustPressed(i32 pad, u32 mask) const = 0;
    virtual bool zd_PadJustReleased(i32 pad, u32 mask) const = 0;

    // 0x10001A80 / 0x10001840 / 0x10001960 only test keys and pads when the game's display is
    // the active window. The host supplies that state in place of GetActiveWindow.
    virtual bool zd_WindowActive() const = 0;

    // vt+0xB8, read by the main menu's 0x10009A60/0x10007F70 hit tests and the game flow's touch
    // feed (0x1019EFF0).
    virtual void zd_MousePosition(core::Vec3* out) const = 0;

    // vt+0xB0 / +0xB4 (0xBA0B20 -> 0x45EF90, 0xBA0B90 -> 0x45F040): a mouse button mask (1 the left)
    // just pressed / just released, as the IO natives' IO_MouseButtonJustPressed / JustReleased
    virtual bool zd_MouseJustPressed(u32 mask) const = 0;
    virtual bool zd_MouseJustReleased(u32 mask) const = 0;

    // io::Interface vt+0xBC: pad, motor (0/1), force 0..1, duration in seconds.
    virtual void zd_PadVibrate(i32 pad, i32 motor, f32 force, f32 duration) = 0;

    // [I] Not the exe's interface: the DLL's own Win32 call. While the keyboard input's +0x428 is set
    // the player controller's update (0x100F4380 -> 0x10004500) puts the system cursor at the centre
    // of the game's window (GetWindowRect, SetCursorPos) when that window is the active one; the host
    // holds the mouse for the frames it was asked to (docs/deviations.md T155).
    virtual void zd_CursorCentre() = 0;

protected:
    ~Interface() = default;
};

}  // namespace io
