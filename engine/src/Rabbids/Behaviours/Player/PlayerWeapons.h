#pragma once

#include "Rabbids/Behaviours/Behaviour.h"

// PlayerWeapons (header): BehaviourMountedWeapon, BehaviourWeaponSwitch, BehaviourWeaponCurrent, BehaviourWeaponClear.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   PlayerWeapons.h         BehaviourMountedWeapon
//   PlayerWeapons.h          BehaviourWeaponSwitch
//   PlayerWeapons.h         BehaviourWeaponCurrent
//   PlayerWeapons.h           BehaviourWeaponClear

namespace Rabbids {

class InteractiveTemplate;
class MountedWeapon;

// 0x100D8850, vtable 0x1031AA08: the actor's mounted-gun interaction (0x5B).
class BehaviourMountedWeapon final : public Behaviour {
public:
    BehaviourMountedWeapon(InteractiveTemplate* interaction = nullptr, MountedWeapon* weapon = nullptr)
        : template_(interaction), weapon_(weapon) {}
    i32 id() const override { return 0x5B; }
    void enter(bool resumed) override;        // 0x100F7C50
    i32 update(f32 dt, bool abort) override;  // 0x101005B0
    void exit(bool aborted) override;         // 0x100F97E0

private:
    i32 state_ = 0;
    Gear::Vec3 initialSight_{};
    InteractiveTemplate* template_ = nullptr;
    MountedWeapon* weapon_ = nullptr;
    i32 cancelCount_ = 0;
    bool exitActionStarted_ = false;
};

// Behaviour 0x25 (vtable 0x1031A938, 0x14 bytes; prio 4, channels 0x11, blocked 0x10): a weapon
// taken out of the inventory: a type's (mode 2: the save's current item, a weapon picked up with
// nothing equipped), the next melee weapon's (mode 0, the wheel up) or the previous gun's (mode 1,
// the wheel down), through the selection (0x100E6BE0) and its switch (0x100E6890); done once the
// switch is over, or into the aim when it's wanted during the take-out. docs/gameplay/
// inventory.md 4.2.
class BehaviourWeaponSwitch final : public Behaviour {
public:
    // 0x1000E120 (the table's factory): mode 0, no type
    BehaviourWeaponSwitch() = default;

    // 0x100D8920 with the mode (+0xC) and the type (+0x10) set as its makers set them
    BehaviourWeaponSwitch(i32 mode, i32 type) : mode_(mode), type_(type) {}

    i32 id() const override { return 0x25; }
    void enter(bool resumed) override;         // 0x100F83A0
    i32 update(f32 dt, bool abort) override;   // 0x10104290
    i32 stop(i32 reason) override;             // 0x100F8F40

private:
    bool aimAfter_ = false;  // +8
    i32 mode_ = 0;           // +0xC
    i32 type_ = -1;          // +0x10
};

// Behaviour 0x26 (vtable 0x1031A8D0, 0x14 bytes; prio 3, channels 0x11, blocked 0x10): two item
// types (+0xC, +0x10) made the inventory's current type in turn, each with its weapon's HUD state
// refreshed when it's the weapon in hand's (0x100E5740); done once the switch is over. The actor's
// spawn starts it with the Browning and 0 when the inventory holds a Browning (0x100E2BD0:
// 0x100D85B0, 0x10105F60(1, 0)). docs/gameplay/inventory.md 4.3.
class BehaviourWeaponCurrent final : public Behaviour {
public:
    // 0x100D85B0 (+8 1, the types −1), then 0x10105F60(first, second): +0xC, +0x10, +8 = second
    BehaviourWeaponCurrent() = default;
    BehaviourWeaponCurrent(i32 first, i32 second) : sound_(u8(second) != 0), types_{first, second} {}

    i32 id() const override { return 0x26; }
    void enter(bool resumed) override;        // 0x100F69E0
    i32 update(f32 dt, bool abort) override;  // 0x100FA8B0

private:
    bool sound_ = true;         // +8: (0x100E5740's last argument) the effects kit's sound 0x14
    i32 types_[2] = {-1, -1};   // +0xC, +0x10
};

// Behaviour 0x27, vtable 0x1031A904: remove weapon instances, then wait for the lowering action.
class BehaviourWeaponClear final : public Behaviour {
public:
    i32 id() const override { return 0x27; }
    void enter(bool resumed) override;        // 0x100F7F40
    i32 update(f32 dt, bool abort) override;  // 0x100FA8B0
};

}  // namespace Rabbids
