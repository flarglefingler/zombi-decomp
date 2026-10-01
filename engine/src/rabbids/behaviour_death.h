#pragma once

#include "rabbids/behaviour.h"

// Behaviour 2, an entity's death (the shared class: vtable 0x1031A388, 0x58 bytes, factory
// 0x1000D9D0; the zombies' table: priority 5, channels 1, blocked 1): started directly by the
// Entity's update once the actor is dead (Actor::deathCheck, 0x10253210), it never ends by itself
// (the decay, behaviour 3, aborts it). Its enter and its update switch the puppet's soft collision
// off, so a dead body no longer pushes or blocks anyone. docs/gameplay/zombies.md 4.4, 6.5;
// docs/gameplay/melee.md.
namespace rabbids {

class zd_BehaviourDeath final : public zd_Behaviour {
public:
    i32 id() const override { return 2; }
    // 0x10262980: the health to 0 (vt+0xE0(0, 0, 1)), +8 = 0, +0xC = −1, +0x50 = 0, the actor's
    // death start (vt+0x1A8), +0x54 = 0; the puppet (vt+0xA4): its soft collision (vt+0xE0) off
    // (0x10012C80(0)). [I] Not mirrored: the puppet's 0x10265500, the ragdoll (0x10049490's +0x478:
    // MOTION isn't implemented, so +8 stays 0), the game's statistics (0x102DB5C0, 0x1010AB30), the
    // jammer's sound (item 0x2B) and the game flow's part with bit 6 (0x1010A9B0)
    void enter(bool resumed) override;
    // 0x10262D80: (vt+0x184 / +0x1B0 once, vt+0x1AC: [I] not mirrored) the puppet's soft collision
    // off again and its custom bit 8 set (0x10012C80(0), 0x10012CC0(8, 0)); the ragdoll's part
    // (+8 >= 1: none here); running, or aborted (3) when asked. [I] The puppet put in category 2
    // when its signal list 6006 is crossed (vt+0x94(0)'s vt+0x64(0x1776)) isn't mirrored
    i32 update(f32 dt, bool abort) override;
    // 0x10262D00: the puppet's own sound list stopped (0x10274FF0 on +0x1B4); (vt+0x1B4, nothing;
    // vt+0x1C0 unless behaviour 3 is running: [I] not mirrored, the decay isn't)
    void exit(bool aborted) override;

private:
    i32 ragdoll_ = 0;      // +8: the ragdoll's state (0 none)
    i32 f0C_ = -1;         // +0xC
    f32 f50_ = 0;          // +0x50
    bool started_ = false; // +0x54: vt+0x184's latch
};

}  // namespace rabbids
