#pragma once

#include <functional>
#include <utility>

#include "Abi/Input.h"
#include "Input/Input.h"

namespace LyN::Input {

// LyN's pad view over XInputGetState, 0x54F850 -> 0x5677A0/0x567340 -> 0xBB6F60/0xBB7940.
class PadInterface final : public ::io::Interface {
public:
    i32 drcPadIndex() const override { return -1; }  // 0xBA0A00
    i32 xboxPadIndex() const override;
    f32 padDeadZone() const override { return deadZone_; }
    void padDeadZoneSet(f32 zone) override { deadZone_ = zone; }  // 0xBB4D00
    bool padExists(i32 pad) const override;
    void padStick(Gear::Vec3* out, i32 pad, i32 stick) const override;
    bool padInUse(i32 pad) const override;
    bool padLastUsed(i32 pad) const override;
    bool padHeld(i32 pad, u32 mask) const override;
    bool padJustPressed(i32 pad, u32 mask) const override;
    bool padJustReleased(i32 pad, u32 mask) const override;
    bool windowActive() const override;
    void mousePosition(Gear::Vec3* out) const override;
    bool mouseJustPressed(u32 mask) const override { return IO_MouseButtonJustPressed(i64(mask)) != 0; }
    bool mouseJustReleased(u32 mask) const override { return IO_MouseButtonJustReleased(i64(mask)) != 0; }
    void padVibrate(i32 pad, i32 motor, f32 force, f32 duration) override;
    void cursorCentre() override { cursorCentred_ = true; }

    void rumbleOutputSet(std::function<void(i32, u16, u16, u32)> output) { rumble_ = std::move(output); }

    // Whether the gamecode put the cursor at the window's centre (cursorCentre) since the last
    // call: the host's mouse capture for the frames it does
    bool cursorCentredTake() {
        const bool centred = cursorCentred_;
        cursorCentred_ = false;
        return centred;
    }

private:
    f32 deadZone_ = 0.1f;  // +4, 0xBA0790
    std::function<void(i32, u16, u16, u32)> rumble_;
    bool cursorCentred_ = false;
};

}  // namespace LyN::Input
