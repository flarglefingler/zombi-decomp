#pragma once

#include <functional>
#include <utility>

#include "abi/io.h"
#include "io/input.h"

namespace io {

// A stick axis as 0x56E360 reads it: 0 inside the stick's dead zone (stick 0 the left, 1 the right),
// else the value, within -1..1.
f32 padAxis(i16 raw, i32 stick);

// LyN's pad view over XInputGetState, 0x54F850 -> 0x5677A0/0x567340 -> 0xBB6F60/0xBB7940.
class PadInterface final : public Interface {
public:
    i32 zd_DrcPadIndex() const override { return -1; }  // 0xBA0A00
    i32 zd_XboxPadIndex() const override;
    f32 zd_PadDeadZone() const override { return deadZone_; }
    void zd_PadDeadZoneSet(f32 zone) override { deadZone_ = zone; }  // 0xBB4D00
    bool zd_PadExists(i32 pad) const override;
    void zd_PadStick(core::Vec3* out, i32 pad, i32 stick) const override;
    bool zd_PadInUse(i32 pad) const override;
    bool zd_PadLastUsed(i32 pad) const override;
    bool zd_PadHeld(i32 pad, u32 mask) const override;
    bool zd_PadJustPressed(i32 pad, u32 mask) const override;
    bool zd_PadJustReleased(i32 pad, u32 mask) const override;
    bool zd_WindowActive() const override;
    void zd_MousePosition(core::Vec3* out) const override;
    bool zd_MouseJustPressed(u32 mask) const override { return IO_MouseButtonJustPressed(i64(mask)) != 0; }
    bool zd_MouseJustReleased(u32 mask) const override { return IO_MouseButtonJustReleased(i64(mask)) != 0; }
    void zd_PadVibrate(i32 pad, i32 motor, f32 force, f32 duration) override;
    void zd_CursorCentre() override { cursorCentred_ = true; }

    void zd_RumbleOutputSet(std::function<void(i32, u16, u16, u32)> output) { rumble_ = std::move(output); }
    // Whether the gamecode put the cursor at the window's centre (zd_CursorCentre) since the last
    // call: the host's mouse capture for the frames it does
    bool zd_CursorCentredTake() {
        const bool centred = cursorCentred_;
        cursorCentred_ = false;
        return centred;
    }

private:
    f32 deadZone_ = 0.1f;  // +4, 0xBA0790
    std::function<void(i32, u16, u16, u32)> rumble_;
    bool cursorCentred_ = false;
};

}  // namespace io
