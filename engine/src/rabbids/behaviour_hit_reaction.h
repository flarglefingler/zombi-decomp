#pragma once

#include "rabbids/behaviour_hit.h"

// An actor's hit reaction standing, behaviour 7 (0x98 bytes, vtable 0x103464F4; the zombie's made
// by 0x10092E50, initialised by 0x10262650; enter 0x10260650, update 0x10261E20): the paf's damage
// by the bone it hit (the records' most frequent body part, 0x102668E0: a push hits the spine;
// the head's multiplier unless the type has 0x100000), applied (0x1025FDE0), graded by the combo
// meter (0x10254900), then the reaction it plays. docs/gameplay/melee.md 5.3.
// [I] Only the enter's damage part is mirrored (the bone, the headshot, the multiplier, the apply,
// the combo); the reaction (the actor's vt+0x140, the leg fall, the stance categories 0x22 / 0x23,
// the impulse and ragdoll, the blood, the sounds) and the update are the next package's
// (docs/gameplay/zombies.md 10, package 10), as is the zombie's table that schedules it.
namespace rabbids {

class zd_BehaviourHitReaction final : public zd_BehaviourHit {
public:
    i32 id() const override { return 7; }
    // 0x10260650 (its damage part)
    void enter(bool resumed) override;
    // 0x10261E20. [I] The next package's: done
    i32 update(f32 dt, bool abort) override {
        (void)dt;
        return abort ? kAborted : kDone;
    }

    // What the enter found, for the tools
    u32 bone() const { return bone_; }        // +0x84: the hit bone's hash
    bool headshot() const { return head_; }   // +0x7F
    f32 damageApplied() const { return damageApplied_; }  // +0x34 after the multiplier
    i32 level() const { return level_; }      // the combo meter's grade
    bool down() const { return down_; }       // the meter's overflow (the knock-down)

private:
    u32 bone_ = 0;               // +0x84
    bool armourHit_ = false;     // +0x89
    bool comboAnimate_ = false;  // +0x8C: the combo meter lets the reaction animate
    f32 damageApplied_ = 0;
    i32 level_ = 0;
    bool down_ = false;
};

// 0x102668E0: the bone a paf's records hit most (those of kind 1, by their body part through the
// table 0 Spine, 1 RightLeg, 2 / 3 LeftLeg, 4 RightLeg, 5 Spine, 6 Head, 7 / 8 LeftForeArm, 9 / 10
// RightForeArm); Spine (0x530EC1CB) without one
u32 zd_PafBone(const std::vector<zd_PafBodyPart>& parts);

}  // namespace rabbids
