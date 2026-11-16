#pragma once

#include "Rabbids/Behaviours/Zombies/behaviour_hit_reaction.h"

// A hit that throws a zombie into its ragdoll, behaviour 9 (0xA0 bytes, the hit reaction's class
// under vtable 0x103243DC: the zombie's table's factory 0x10090DA0, or the defaults of 0x10254630
// and the finishing blow's kill 0x100991A0; enter 0x10261440, update 0x10261ED0): the hit's enter,
// then, when the combo animates, the action frozen and stopped, the body laid down (category 2) and
// handed to the ragdoll (+0x284, command 0x35) with the paf's impulse on the hit body (central, a
// shot's); it ends once the ragdoll rests after 1 s, or after 5 s. docs/gameplay/melee.md 5.3, 6;
// docs/formats/motion.md 5.3.
namespace rabbids {

class BehaviourHitReactionRagdoll final : public BehaviourHitReaction {
public:
    i32 id() const override { return 9; }

    // 0x10262730(paf, b): +0x7C the paf's kill bit, +0x7D / +0x7E = 0, the paf copied, +0x88 = b,
    // +0x8B, +0x7D, +0x89 cleared
    void initRagdoll(const DamageInfo& paf, bool b) {
        kill_ = (paf.type >> 23) & 1;
        animate_ = false;
        genericB1_ = false;
        paf_ = paf;
        armourCheck_ = b;
        b8B_ = false;
        armourHit_ = false;
    }

    // 0x10261440
    void enter(bool resumed) override;

    // 0x10261ED0: both timers counted down; done once the enemy puppet's ragdoll rests (vt+0xB4(0))
    // with the first out, or the second out; 3 when aborted
    i32 update(f32 dt, bool abort) override;

private:
    f32 restTime_ = 1.0f;  // +0x98
    f32 maxTime_ = 5.0f;   // +0x9C
};

}  // namespace rabbids
