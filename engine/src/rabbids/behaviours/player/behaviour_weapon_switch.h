#pragma once

#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x25 (vtable 0x1031A938, 0x14 bytes; prio 4, channels 0x11, blocked 0x10): a weapon
// taken out of the inventory: a type's (mode 2: the save's current item, a weapon picked up with
// nothing equipped), the next melee weapon's (mode 0, the wheel up) or the previous gun's (mode 1,
// the wheel down), through the selection (0x100E6BE0) and its switch (0x100E6890); done once the
// switch is over, or into the aim when it's wanted during the take-out. docs/gameplay/
// inventory.md 4.2.
namespace rabbids {

class zd_BehaviourWeaponSwitch final : public zd_Behaviour {
public:
    // 0x1000E120 (the table's factory): mode 0, no type
    zd_BehaviourWeaponSwitch() = default;

    // 0x100D8920 with the mode (+0xC) and the type (+0x10) set as its makers set them
    zd_BehaviourWeaponSwitch(i32 mode, i32 type) : mode_(mode), type_(type) {}

    i32 id() const override { return 0x25; }
    void enter(bool resumed) override;         // 0x100F83A0
    i32 update(f32 dt, bool abort) override;   // 0x10104290
    i32 stop(i32 reason) override;             // 0x100F8F40

private:
    bool aimAfter_ = false;  // +8
    i32 mode_ = 0;           // +0xC
    i32 type_ = -1;          // +0x10
};

}  // namespace rabbids
