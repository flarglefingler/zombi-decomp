#pragma once

#include "rabbids/behaviour.h"

// The death, behaviour 2 (0x58 bytes, vtable 0x1031A388, made by the table's 0x1000D9D0 or the
// default of 0x1019AF50; prio 5, channels 1, blocked 1): the actor's update starts it once the actor
// is dead (rabbids/actor.h). Its enter (0x10262980) sets the health to 0 and calls the actor's
// death start (vt+0x1A8: the player's 0x100DD790, its death action); its update (0x10262D80) runs
// until aborted. [I] What the game flow does with a dead player (vt+0x184 / +0x1AC / +0x1B0: the
// death's camera, the zombified respawn) and a zombie's part (vt+0xA4: its ragdoll, its sounds,
// its cadaver) aren't mirrored. docs/gameplay/melee.md 7.1.
namespace rabbids {

class zd_BehaviourDeath final : public zd_Behaviour {
public:
    i32 id() const override { return 2; }
    void enter(bool resumed) override;           // 0x10262980
    i32 update(f32 dt, bool abort) override;     // 0x10262D80
    void exit(bool aborted) override;            // 0x10262D00

private:
    i32 state_ = 0;      // +8
    i32 f0C_ = -1;       // +0xC
    bool started_ = false;  // +0x54
};

}  // namespace rabbids
