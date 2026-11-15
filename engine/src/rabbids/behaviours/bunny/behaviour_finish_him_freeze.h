#pragma once

#include "rabbids/behaviours/behaviour.h"

// Behaviour 0x59 of the zombies' table (vtable 0x10324200, 0x14 bytes; prio 5, channels 0x12,
// blocked 0x12; zd_: the class's name isn't known): the zombie held still while the player's
// finishing blow runs (its brain's state 8, 0x100B7BA0): its current action slowed to a stop over
// 0.1 s; it never ends by itself (the blow's end kills the zombie, docs/gameplay/melee.md 6).
namespace rabbids {

class zd_BehaviourFinishHimFreeze final : public zd_Behaviour {
public:
    i32 id() const override { return 0x59; }  // 0x10091450

    // 0x100916B0: the time 0, the slow-down 0.1 s, the speed the action plays at now (0x1025BD40:
    // the puppet's +0xFC, 1 without a puppet), at least 0.01
    void enter(bool resumed) override;

    // 0x100919D0: the puppet's current action's speed (0x1025BF00) from that speed down to 0.01 by
    // time / 0.1 (at most 1); 3 when aborted, else 0; the time counted after
    i32 update(f32 dt, bool abort) override;

    // 0x10091760: the current action's speed back
    void exit(bool aborted) override;

private:
    f32 time_ = 0;          // +8
    f32 duration_ = 0.1f;   // +0xC
    f32 speed_ = 0;         // +0x10
};

}  // namespace rabbids
