#pragma once

#include <functional>
#include <utility>

#include "abi/io.h"

namespace io {

// LyN's pad view over XInputGetState, 0x54F850 -> 0x5677A0/0x567340 -> 0xBB6F60/0xBB7940.
class PadInterface final : public Interface {
public:
    i32 zd_DrcPadIndex() const override { return -1; }  // 0xBA0A00
    i32 zd_XboxPadIndex() const override;
    bool zd_PadExists(i32 pad) const override;
    void zd_PadStick(core::Vec3* out, i32 pad, i32 stick) const override;
    bool zd_PadInUse(i32 pad) const override;
    bool zd_PadHeld(i32 pad, u32 mask) const override;
    bool zd_PadJustPressed(i32 pad, u32 mask) const override;
    bool zd_PadJustReleased(i32 pad, u32 mask) const override;
    bool zd_WindowActive() const override;
    void zd_MousePosition(core::Vec3* out) const override;
    void zd_PadVibrate(i32 pad, i32 motor, f32 force, f32 duration) override;

    void zd_RumbleOutputSet(std::function<void(i32, u16, u16, u32)> output) { rumble_ = std::move(output); }
    // Whether the gamecode read the pointer (vt+0xB8) since the last call: its menus use the absolute
    // pointer (0x10009A60), which a host's mouse capture would hold still
    bool zd_PointerReadTake() {
        const bool read = pointerRead_;
        pointerRead_ = false;
        return read;
    }

private:
    std::function<void(i32, u16, u16, u32)> rumble_;
    mutable bool pointerRead_ = false;
};

}  // namespace io
