#pragma once

#include "Rabbids/Behaviours/Behaviour.h"

// The behaviours of a dead actor: the death itself, then the decay of the corpse.
//   BehaviourDeath  slot 2: starts when the actor is dead; sets the health to 0, starts the actor's death, switches the
//                   puppet's soft collision off, and runs the Nursery jammer's two scare phases (BoohDeath, BOUH)
//   BehaviourDecay  slot 3: the released corpse's decay, a 7 second clock
// Was: behaviour_death.h / behaviour_death.cpp (BehaviourDeath), behaviour_decay.h / behaviour_decay.cpp
// (BehaviourDecay).
// Docs: docs/player.md, Behaviours; docs/gameplay/zombies.md 4.4; docs/gameplay/zombie_types.md 8.4.
namespace Rabbids {

class BunnyActor;
class CAM_BaseCamera;

// The death, behaviour 2 (0x58 bytes, vtable 0x1031A388, made by the table's 0x1000D9D0 or the
// default of 0x1019AF50; prio 5, channels 1, blocked 1): the actor's update starts it once the actor
// is dead (Rabbids/Entity/Actor.h). Its enter (0x10262980) sets the health to 0, calls the actor's death
// start (vt+0x1A8: the player's 0x100DD790, its death action; the zombie's 0x10095D50) and switches
// the puppet's soft collision off, which its update (0x10262D80) does again every frame, so a dead
// body no longer pushes or blocks anyone; it runs until aborted by decay. The Nursery
// jammer's second death phase follows her CamProp1 before releasing the player view.
// docs/gameplay/zombies.md 4.4 and gameplay/zombie_types.md 8.4.
class BehaviourDeath final : public Behaviour {
public:
    i32 id() const override { return kBehaviourDeath; }

    // 0x10262980: the health to 0 (vt+0xE0(0, 0, 1)), +8 = 0, +0xC = −1, +0x50 = 0, the actor's
    // death start (vt+0x1A8), +0x54 = 0; the puppet (vt+0xA4): its soft collision (vt+0xE0) off
    // (0x10012C80(0)); a jammer's BoohDeath (0x10001E) and phase 1 (her BunnyActor, 0x10049490's
    // +0x478). [I] Not mirrored: the game's statistics (0x102DB5C0, 0x1010AB30) or, with vt+0x180,
    // item 0x2B, and the game flow's part with bit 6 (0x1010A9B0)
    void enter(bool resumed) override;

    // 0x10262D80: death callbacks, soft-collision reset, the jammer's BoohDeath /
    // scan-or-search / BOUH phases and her completed death; signal 6006 sets category 2.
    i32 update(f32 dt, bool abort) override;

    // 0x10262D00: the puppet's own sound list stopped (0x10274FF0 on +0x1B4); (vt+0x1B4, nothing;
    // vt+0x1C0 unless behaviour 3 is running: [I] not mirrored, the decay isn't)
    void exit(bool aborted) override;

private:
    // +8: the jammer's death phase
    enum JammerPhase : i32 {
        kPhaseNone = 0,       // not a jammer's death, or it is finished
        kPhaseBoohDeath = 1,  // her BoohDeath plays; the corpse waits for a scan or a search
        kPhaseBouh = 2        // the BOUH scare: the player's camera follows her CamProp1
    };

    void jammerStart(BunnyActor& jammer);
    bool jammerUpdate(BunnyActor& jammer);
    Gear::Mat4 jammerCamera_{};                // +0x10: the player's saved world camera frame
    CAM_BaseCamera* scannerCamera_ = nullptr;  // +0x50: camera replaced during the scare
    i32 state_ = kPhaseNone;                   // +8: the jammer's death phase
    i32 scareUpdate_ = -1;                     // +0xC: the BOUH phase's update count, from 0 (-1 before the first)
    bool started_ = false;                     // +0x54: vt+0x184's latch
};

// 0x1010C290, vtable 0x1031A3BC: released corpse decay, behaviour 3.
class BehaviourDecay final : public Behaviour {
public:
    i32 id() const override { return kBehaviourDecay; }
    void enter(bool resumed) override;
    i32 update(f32 dt, bool abort) override;
    void exit(bool aborted) override;

private:
    f32 clock_ = 0;  // +8
};

}  // namespace Rabbids
