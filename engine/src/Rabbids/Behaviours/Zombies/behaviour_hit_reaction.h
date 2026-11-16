#pragma once

#include "Rabbids/Behaviours/behaviour_hit.h"

// A zombie's hit reaction, behaviour 7 (0x98 bytes, constructor 0x1025FD60, vtable 0x103464F4; the
// zombie's table's factory 0x10090CC0, initialised by 0x10262650 from the paf; enter 0x10260650,
// update 0x10261E20): the paf's damage by the bone it hit (the records' most frequent body part,
// 0x102668E0: a push hits the spine; the head's multiplier unless the type has 0x100000; an
// armour's factor), applied (0x1025FDE0), graded by the combo meter (0x10254900), then the
// reaction: the cut (the dismemberment's sets), the turn to face the attacker, the fall, the
// generic action the zombie's vt+0x140 (0x10096850) picks, the melee combo's stance, the effects
// (blood: recorded), the knock-down or the death's lying down (category 2, a ragdoll when one may
// run), the sounds. Behaviours 8 and 9 are the same class with other vtables and inits
// (Rabbids/Behaviours/Zombies/behaviour_hit_reaction_down.h, _ragdoll.h). docs/gameplay/melee.md 5.3.
namespace rabbids {

class BehaviourHitReaction : public BehaviourHit {
public:
    BehaviourHitReaction() = default;
    i32 id() const override { return 7; }

    // 0x10260650
    void enter(bool resumed) override;

    // 0x10261E20: the base's update (0x10261D10); running, a jammer's turn left (+0x90) applied to
    // the enemy puppet's pending turn (+0xE0) at up to π rad/s
    i32 update(f32 dt, bool abort) override;

    // 0x10262650 (the zombie's 0x10254630 passes b = 1): BehaviourHit::init, +0x90 = 0, +0x89 /
    // +0x8A cleared
    void initHit(const DamageInfo& paf, bool b);

    // 0x102626A0, Sondra: the forced head reaction without a dispatched PAF.
    void initSniperHit(core::Vec3 position, core::Vec3 direction);

    // What the enter found, for the tools
    u32 bone() const { return bone_; }        // +0x84: the hit bone's hash
    bool headshot() const { return m_UseHeadHealth; }   // +0x7F
    f32 damageApplied() const { return damageApplied_; }  // +0x34 after the multiplier
    i32 level() const { return level_; }      // the combo meter's grade
    bool down() const { return down_; }       // dead or knocked down (the meter's overflow)
    i32 reaction() const { return reaction_; }  // the generic action vt+0x140 gave
    i32 fall() const { return fall_; }
    bool front() const { return front_; }

protected:
    u32 bone_ = 0;               // +0x84
    bool armourCheck_ = true;    // +0x88 (0x1025FD60: 1; the ragdolled hit's init sets it)
    bool armourHit_ = false;     // +0x89
    bool headForced_ = false;    // +0x8A: the head without the records
    bool comboAnimate_ = true;   // +0x8C: the combo meter lets the reaction animate
    f32 turnLeft_ = 0;           // +0x90: a jammer's turn still to make

    // The tools' copy of the enter's locals
    f32 damageApplied_ = 0;
    i32 level_ = 0;
    bool down_ = false;
    i32 reaction_ = -1;
    i32 fall_ = 0;
    bool front_ = true;
};

// 0x102668E0: the bone a paf's records hit most (those of kind 1, by their body part through the
// table 0 Spine, 1 RightLeg, 2 / 3 LeftLeg, 4 RightLeg, 5 Spine, 6 Head, 7 / 8 LeftForeArm, 9 / 10
// RightForeArm); Spine (0x530EC1CB) without one
u32 pafBone(const std::vector<DamageInfoBodyPart>& parts);

}  // namespace rabbids
