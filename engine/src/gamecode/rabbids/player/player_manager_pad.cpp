// The Xbox 360 groups built by 0x10005210 from Mng_Player's m_PadMapping_Xbox360Pad. The
// per-group actions remain data: PlayerManager reads the 28 lists from that reflection table.

#include "rabbids/player/player_manager.h"

#include <algorithm>
#include <cmath>

#include "rabbids/interfaces.h"

namespace rabbids {

void PlayerManager::readPadActions(f32 dt) {
    io::Interface* io = g_io_Interface;
    const i32 pad = player_.pad;
    if (!io || !io->zd_WindowActive() || !io->zd_PadExists(pad)) {
        padGroupHeld_.fill(false);
        rightTriggerTime_ = 0;
        rightTriggerWasHeld_ = false;
        for (int i = 0; i < 2; i++) dpadTapTime_[i] = 0, dpadTapWaiting_[i] = dpadDoubleActive_[i] = false;
        return;
    }

    const auto button = [&](u32 mask) { return io->zd_PadHeld(pad, mask); };
    const auto justPressed = [&](u32 mask) { return io->zd_PadJustPressed(pad, mask); };
    const auto justReleased = [&](u32 mask) { return io->zd_PadJustReleased(pad, mask); };
    const bool rt = button(0x80);
    bool shortRT = false, longRT = false;
    // 0x10005CC0 / 0x10005C30: group 20 emits a short RT pulse on release at <= 0.5 s;
    // group 21 emits when the hold crosses 0.5 s (its group has no default actions).
    if (rt) {
        const f32 before = rightTriggerTime_;
        rightTriggerTime_ += dt;
        longRT = before <= 0.5f && rightTriggerTime_ > 0.5f;
    } else if (rightTriggerWasHeld_) {
        shortRT = rightTriggerTime_ > 0 && rightTriggerTime_ <= 0.5f;
        longRT = rightTriggerTime_ > 0.5f;
        rightTriggerTime_ = 0;
    }
    rightTriggerWasHeld_ = rt;

    // 0x10005B80 / 0x10004DB0: groups 23 and 24 are a second D-pad press within 0.5 s,
    // held until its release. Their first press remains groups 9/11's holster 2/1.
    for (int i = 0; i < 2; i++) {
        const u32 mask = i == 0 ? 0x2000 : 0x8000;
        if (justPressed(mask)) {
            if (dpadTapWaiting_[i] && dpadTapTime_[i] < 0.5f) {
                dpadDoubleActive_[i] = true;
                dpadTapWaiting_[i] = false;
                dpadTapTime_[i] = 0;
            } else {
                dpadTapWaiting_[i] = true;
                dpadTapTime_[i] = 0;
            }
        } else if (dpadTapWaiting_[i]) {
            dpadTapTime_[i] += dt;
            if (dpadTapTime_[i] >= 0.5f) dpadTapWaiting_[i] = false, dpadTapTime_[i] = 0;
        }
        if (justReleased(mask)) dpadDoubleActive_[i] = false;
    }

    core::Vec3 left{}, right{};
    io->zd_PadStick(&left, pad, 0);
    io->zd_PadStick(&right, pad, 1);
    for (size_t group = 0; group < 28 && group < padXbox360_.size(); group++) {
        bool down = false;
        switch (group) {
            case 0: down = button(0x1); break;       // A
            case 1: down = button(0x2); break;       // B
            case 2: down = button(0x4); break;       // X
            case 3: down = button(0x8); break;       // Y
            case 4: down = button(0x100); break;     // Back
            case 5: down = button(0x200); break;     // Start
            case 6: down = button(0x400); break;     // left stick click (0x10004B00)
            case 7: down = button(0x800); break;     // right stick click
            case 8: down = button(0x1000); break;    // D-pad up
            case 9: down = button(0x2000); break;    // right
            case 10: down = button(0x4000); break;   // down
            case 11: down = button(0x8000); break;   // left
            case 12: down = button(0x10000); break;  // Gear button 9, absent on XInput
            case 13: down = button(0x10); break;     // LB
            case 14: down = button(0x20); break;     // RB
            case 15: down = button(0x40); break;     // LT
            case 16: down = rt; break;               // RT
            case 17: down = left.x != 0 || left.y != 0; break;
            case 18: down = right.x != 0 || right.y != 0; break;
            case 19: down = button(0x10) && button(0x20); break;    // LB + RB (0x10004D50)
            case 20: down = shortRT; break;                         // tap RT, <= 0.5 s
            case 21: down = longRT; break;                          // long RT
            case 22: down = rt || button(0x800); break;             // 0x10004B80's two alternatives
            case 23: down = button(0x2000) && dpadDoubleActive_[0]; break;
            case 24: down = button(0x8000) && dpadDoubleActive_[1]; break;
            case 25: down = button(0x40) && button(0x1000); break; // LT + up
            case 26: down = button(0x40) && button(0x4000); break; // LT + down
            case 27: break;                                        // mask 0
        }
        const bool changed = down != padGroupHeld_[group];
        padGroupHeld_[group] = down;
        for (u32 action : padXbox360_[group]) {
            // The menus' actions (0x100..0x120: B 0x119 and Back 0x11A the screens' close, A 0x103,
            // X 0x101, Y 0x106, LB / RB 0x11B / 0x11C, ...) take the group's binding into the same
            // condition as their keys (0x10005210; read by 0x10007220 in the menus' set)
            if (action - 0x100 < 0x21) {
                if (down) menuHeld_[action - 0x100] = menuPadHeld_[action - 0x100] = true;
                if (changed) menuChanged_[action - 0x100] = menuPadChanged_[action - 0x100] = true;
            }
            if (action >= action::kCount) continue;
            if (down) held_[action] = true;
            if (changed) changed_[action] = true;
        }
    }
}

}  // namespace rabbids
