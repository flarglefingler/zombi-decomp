#pragma once

#include "rabbids/behaviours/behaviour.h"

// The death, behaviour 2 (0x58 bytes, vtable 0x1031A388, made by the table's 0x1000D9D0 or the
// default of 0x1019AF50; prio 5, channels 1, blocked 1): the actor's update starts it once the actor
// is dead (rabbids/entity/actor.h). Its enter (0x10262980) sets the health to 0, calls the actor's death
// start (vt+0x1A8: the player's 0x100DD790, its death action; the zombie's 0x10095D50) and switches
// the puppet's soft collision off, which its update (0x10262D80) does again every frame, so a dead
// body no longer pushes or blocks anyone; it runs until aborted (the decay, behaviour 3). [I] What
// the game flow does with a dead player (vt+0x184 / +0x1AC / +0x1B0: the death's camera, the
// zombified respawn) and a zombie's ragdoll and cadaver aren't mirrored. docs/gameplay/melee.md
// 7.1; docs/gameplay/zombies.md 4.4, 6.5.
namespace rabbids {

class zd_BehaviourDeath final : public zd_Behaviour {
public:
    i32 id() const override { return 2; }
    // 0x10262980: the health to 0 (vt+0xE0(0, 0, 1)), +8 = 0, +0xC = −1, +0x50 = 0, the actor's
    // death start (vt+0x1A8), +0x54 = 0; the puppet (vt+0xA4): its soft collision (vt+0xE0) off
    // (0x10012C80(0)); a jammer's BoohDeath (0x10001E) and phase 1 (her BunnyActor, 0x10049490's
    // +0x478). [I] Not mirrored: the game's statistics (0x102DB5C0, 0x1010AB30) or, with vt+0x180,
    // item 0x2B, and the game flow's part with bit 6 (0x1010A9B0)
    void enter(bool resumed) override;
    // 0x10262D80: (vt+0x184 / +0x1B0 once, vt+0x1AC: [I] not mirrored) the puppet's soft collision
    // off again and its custom bit 8 set (0x10012C80(0), 0x10012CC0(8, 0)); the jammer's phase 1
    // (+8: her death handled, then finished; the BOUH's phase 2 isn't mirrored); the puppet in
    // category 2 when its signal list 6006 is crossed now
    // (vt+0x94(0)'s vt+0x64(0x1776)); running, or aborted (3) when asked
    i32 update(f32 dt, bool abort) override;
    // 0x10262D00: the puppet's own sound list stopped (0x10274FF0 on +0x1B4); (vt+0x1B4, nothing;
    // vt+0x1C0 unless behaviour 3 is running: [I] not mirrored, the decay isn't)
    void exit(bool aborted) override;

private:
    i32 state_ = 0;         // +8: the jammer's death phase (0 none, 1 BoohDeath, 2 BOUH)
    i32 f0C_ = -1;          // +0xC
    f32 f50_ = 0;           // +0x50
    bool started_ = false;  // +0x54: vt+0x184's latch
};

}  // namespace rabbids
