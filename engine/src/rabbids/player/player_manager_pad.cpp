// The Xbox 360 groups built by 0x10005210 from Mng_Player's m_PadMapping_Xbox360Pad. The
// per-group actions remain data: PlayerManager reads the 28 lists from that reflection table.

#include "rabbids/player/player_manager.h"

#include <algorithm>
#include <cmath>

#include "rabbids/interfaces.h"

namespace rabbids {

namespace {
// The Xbox table's groups 20 and 21 (0x10005210: cases 0x14 and 0x15) and their threshold (+0x10,
// 0x3F000000)
constexpr u32 kShortTriggerGroup = 20, kLongTriggerGroup = 21;
constexpr f32 kTriggerLong = 0.5f;
}  // namespace

void PlayerManager::readPadActions(f32 dt) {
    io::Interface* io = g_io_Interface;
    const i32 pad = player_.pad;
    if (triggerPress_.empty()) triggerPressMake();
    if (!io || !io->zd_WindowActive() || !io->zd_PadExists(pad)) {
        padGroupHeld_.fill(false);
        triggerPressApply();  // (their reads don't depend on a pad)
        listenersUpdate(dt);  // (the updates read io with their own window test)
        return;
    }

    const auto button = [&](u32 mask) { return io->zd_PadHeld(pad, mask); };
    const bool rt = button(0x80);

    // Groups 23 and 24, the double presses: read as their update left them (0x10004DB0 held: the
    // button held while pressed twice; 0x100057F0 changed: the button just pressed at that update
    // and pressed twice; a release isn't a change), before this frame's update. The DLL's readers
    // of their actions are the inventory's (13, 14, 0x117, 0x118 in 0x101FA990), which the DRC
    // manager runs from the AI manager before the actor's controller updates the bindings, so they
    // see the second press a frame after the single press's own (11, 12, 0x115, 0x116: groups 11
    // and 9, read live) and the hotkeys' first-wins loop reaches quick slot 3 / 4 then. The engine's
    // applications read the actions of the last controlInput, the buttons too (docs/deviations.md
    // T265), so the double press read before its update keeps that frame between them
    std::array<bool, 2> doubleHeld{}, doubleChanged{};
    for (size_t i = 0; i < 2; i++) {
        const zd_DoublePress& d = dpadDouble_[i];
        doubleHeld[i] = button(d.mask) && d.active;
        doubleChanged[i] = d.justPressed && d.active;
    }

    core::Vec3 left{}, right{};
    io->zd_PadStick(&left, pad, 0);
    io->zd_PadStick(&right, pad, 1);
    for (size_t group = 0; group < 28 && group < padXbox360_.size(); group++) {
        bool down = false;
        switch (group) {
            case 0:
                down = button(0x1);
                break;       // A
            case 1:
                down = button(0x2);
                break;       // B
            case 2:
                down = button(0x4);
                break;       // X
            case 3:
                down = button(0x8);
                break;       // Y
            case 4:
                down = button(0x100);
                break;     // Back
            case 5:
                down = button(0x200);
                break;     // Start
            case 6:
                down = button(0x400);
                break;     // left stick click (0x10004B00)
            case 7:
                down = button(0x800);
                break;     // right stick click
            case 8:
                down = button(0x1000);
                break;    // D-pad up
            case 9:
                down = button(0x2000);
                break;    // right
            case 10:
                down = button(0x4000);
                break;   // down
            case 11:
                down = button(0x8000);
                break;   // left
            case 12:
                down = button(0x10000);
                break;  // Gear button 9, absent on XInput
            case 13:
                down = button(0x10);
                break;     // LB
            case 14:
                down = button(0x20);
                break;     // RB
            case 15:
                down = button(0x40);
                break;     // LT
            case 16:
                down = rt;
                break;               // RT
            case 17:
                down = left.x != 0 || left.y != 0;
                break;
            case 18:
                down = right.x != 0 || right.y != 0;
                break;
            case 19:
                down = button(0x10) && button(0x20);
                break;    // LB + RB (0x10004D50)
            case 20:
            case 21:  // the trigger presses: their listeners' state (triggerPressApply)
                padGroupHeld_[group] = false;
                continue;
            case 22:
                down = rt || button(0x800);
                break;             // 0x10004B80's two alternatives
            case 23:
                down = doubleHeld[0];
                break;
            case 24:
                down = doubleHeld[1];
                break;
            case 25:
                down = button(0x40) && button(0x1000);
                break; // LT + up
            case 26:
                down = button(0x40) && button(0x4000);
                break; // LT + down
            case 27:
                break;                                        // mask 0
        }

        bool changed = down != padGroupHeld_[group];
        if (group == 23 || group == 24) changed = doubleChanged[group - 23];  // (0x100057F0)
        padGroupHeld_[group] = down;
        for (u32 action : padXbox360_[group]) {
            // The menus' actions (0x100..0x120: B 0x119 and Back 0x11A the screens' close, A 0x103,
            // X 0x101, Y 0x106, LB / RB 0x11B / 0x11C, ...) take the group's binding into the same
            // condition as their keys (0x10005210; read by 0x10007220 in the menus' set)
            if (action - 0x100 < 0x21) {
                if (down) menuHeld_[action - 0x100] = menuPadHeld_[action - 0x100] = true;
                if (changed) menuChanged_[action - 0x100] = menuPadChanged_[action - 0x100] = true;
            }

            // The group-2 actions (0x200..0x208: A, B, up, down, right, left, Start) are conditions
            // of the same kind (0x10005210): the notebook's popup scrolls with up and down (0x202,
            // 0x203, 0x1021B700)
            if (action - 0x200 < 0x21) {
                if (down) group2Held_[action - 0x200] = true;
                if (changed) group2Changed_[action - 0x200] = true;
            }

            if (action >= action::kCount) continue;
            if (down) held_[action] = true;
            if (down && group <= 16) padButtonHeld_[action] = true;
            if (changed) changed_[action] = true;
        }
    }

    triggerPressApply();

    // The listeners' updates at the controller's update's end (0x10197FE0: each one's vt+0x2C)
    listenersUpdate(dt);
}

void PlayerManager::triggerPressApply() {
    // Groups 20 and 21, the trigger presses, read as their update left them, like the double
    // presses (readPadActions): the short press's held test 0x10005070 (the result with a time past
    // 0) and changed test 0x10005A50 (the result, so for the two frames the result stays set); the
    // long press's 0x10004FC0 (a time past 0.5 s, or its action's key held) and 0x10005940 (its
    // action's key just pressed or released, or the result). Each action has its binding; the read
    // doesn't depend on a pad
    for (const zd_TriggerPress& t : triggerPress_) {
        bool down = false, changed = false;
        if (t.group == kShortTriggerGroup) {
            down = t.result && 0 < t.timer;
            changed = t.result;
        } else {
            down = kTriggerLong < t.timer || actionKeyHeld(t.action);
            changed = actionKeyChanged(t.action) || t.result;
        }

        padGroupHeld_[t.group] = padGroupHeld_[t.group] || down;
        const u32 action = t.action;
        if (action - 0x100 < 0x21) {
            if (down) menuHeld_[action - 0x100] = menuPadHeld_[action - 0x100] = true;
            if (changed) menuChanged_[action - 0x100] = menuPadChanged_[action - 0x100] = true;
        }

        if (action - 0x200 < 0x21) {
            if (down) group2Held_[action - 0x200] = true;
            if (changed) group2Changed_[action - 0x200] = true;
        }

        if (action >= action::kCount) continue;
        if (down) held_[action] = true;
        if (changed) changed_[action] = true;
    }
}

void PlayerManager::actionSetSet(i32 set) {
    // 0x10196A90
    if (actionSet_ == set) return;
    actionSet_ = set;

    // vt+0x24 of the bindings that keep a history: 0x10005B40 (the double presses: timer, waiting,
    // pressed twice and the just-pressed flag cleared) and 0x10005B60 (the trigger's short and long
    // presses: timer and result cleared)
    for (zd_DoublePress& d : dpadDouble_) {
        d.timer = 0;
        d.waiting = false;
        d.active = false;
        d.justPressed = false;
    }

    // 0x10005B60: the trigger presses' timer and result cleared
    for (zd_TriggerPress& t : triggerPress_) {
        t.timer = 0;
        t.result = false;
    }
}

void PlayerManager::doublePressUpdate(f32 dt) {
    // 0x10005B80 for groups 23 and 24 (io::Interface +0xA4 just pressed, +0xA8 just released; the
    // window's test is the reads', not the update's)
    io::Interface* io = g_io_Interface;
    if (!io) return;
    for (zd_DoublePress& d : dpadDouble_) {
        d.justPressed = io->zd_PadJustPressed(player_.pad, d.mask);
        if (d.active) {
            if (io->zd_PadJustReleased(player_.pad, d.mask)) d.waiting = d.active = false;
            continue;
        }

        if (!d.waiting) {
            if (d.justPressed) d.waiting = true;
            continue;
        }

        d.timer += dt;  // (TIME_GetDT)
        if (d.window < d.timer) {
            d.timer = 0;
            d.waiting = false;
        } else if (d.justPressed) {
            d.timer = 0;
            d.active = true;
        }
    }
}

i32 PlayerManager::padBindingGroup(u32 action) const {
    // 0x102D90A0: the groups in order, an action's binding is the first one's that lists it (the
    // later groups find it set already)
    for (size_t g = 0; g < padXbox360_.size(); g++)
        for (u32 a : padXbox360_[g])
            if (a == action) return i32(g);

    return -1;
}

void PlayerManager::triggerPressMake() {
    // 0x102D90A0 makes a binding per action (vt+0x94: 0x10004BA0 for group 20, 0x10004B40 for
    // group 21), each one a listener (0x10197D40: vt+0x28 true puts it in the list at +0x240)
    for (u32 group : {kShortTriggerGroup, kLongTriggerGroup}) {
        if (group >= padXbox360_.size()) continue;
        for (u32 action : padXbox360_[group])
            if (padBindingGroup(action) == i32(group)) triggerPress_.push_back({group, action, 0, false});
    }
}

bool PlayerManager::keyBypassed(u32 action) const {
    // A short trigger press reads no key in its held and changed tests (0x10005070, 0x10005A50): its
    // action's key only feeds its timer (0x10005CC0 -> 0x10004E00 -> 0x10001A80)
    return padBindingGroup(action) == i32(kShortTriggerGroup);
}

void PlayerManager::listenersUpdate(f32 dt) {
    // 0x10197FE0's end: every listener's vt+0x2C(controller, pad); the listeners are independent
    // of each other, so the list's order (the bindings' creation order) does not show
    triggerPressUpdate(dt);
    doublePressUpdate(dt);
}

void PlayerManager::triggerPressUpdate(f32 dt) {
    io::Interface* io = g_io_Interface;

    // The binding's button part (0x10004E00 -> 0x10001A80): its action's key or the pad's button
    // 0x80 (RT), read only while the game's window is the active one
    const bool windowActive = io && io->zd_WindowActive();
    for (zd_TriggerPress& t : triggerPress_) {
        const bool held = windowActive && (actionKeyHeld(t.action) || io->zd_PadHeld(player_.pad, 0x80));
        if (t.group == kShortTriggerGroup) {
            // 0x10005CC0: held, the time counted; let go within the threshold, the result set (the
            // time kept); the result seen for a frame, then the time cleared, then the result taken back
            if (!t.result) {
                if (held) {
                    t.timer = dt + t.timer;  // (TIME_GetDT)
                    continue;
                }

                if (0 < t.timer && t.timer <= kTriggerLong) {
                    t.result = true;
                    continue;
                }
            } else if (t.timer <= 0) {
                t.result = false;
                continue;
            }

            t.timer = 0;
        } else {
            // 0x10005C30: the result is set in the update that takes the time past the threshold,
            // or that finds the button let go after it was passed
            t.result = false;
            if (held) {
                if (t.timer <= kTriggerLong && kTriggerLong < dt + t.timer) t.result = true;
                t.timer = dt + t.timer;
                continue;
            }

            if (kTriggerLong < t.timer) t.result = true;
            t.timer = 0;
        }
    }
}

}  // namespace rabbids
