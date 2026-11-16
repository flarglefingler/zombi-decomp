#pragma once

#include "Rabbids/Behaviours/HitBehaviours.h"

// ZombieHitReactions (header): BehaviourHitReaction, BehaviourHitReactionDown, BehaviourHitReactionRagdoll, BehaviourHitExplosion, BehaviourBurn, BehaviourBurnDeath.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ZombieHitReactions.h           BehaviourHitReaction
//   ZombieHitReactions.h      BehaviourHitReactionDown
//   ZombieHitReactions.h   BehaviourHitReactionRagdoll
//   ZombieHitReactions.h          BehaviourHitExplosion
//   ZombieHitReactions.h                   BehaviourBurn, BehaviourBurnDeath

namespace Rabbids {

// A zombie's hit reaction, behaviour 7 (0x98 bytes, constructor 0x1025FD60, vtable 0x103464F4; the
// zombie's table's factory 0x10090CC0, initialised by 0x10262650 from the paf; enter 0x10260650,
// update 0x10261E20): the paf's damage by the bone it hit (the records' most frequent body part,
// 0x102668E0: a push hits the spine; the head's multiplier unless the type has 0x100000; an
// armour's factor), applied (0x1025FDE0), graded by the combo meter (0x10254900), then the
// reaction: the cut (the dismemberment's sets), the turn to face the attacker, the fall, the
// generic action the zombie's vt+0x140 (0x10096850) picks, the melee combo's stance, the effects
// (blood: recorded), the knock-down or the death's lying down (category 2, a ragdoll when one may
// run), the sounds. Behaviours 8 and 9 are the same class with other vtables and inits
// (Rabbids/Behaviours/Zombies/ZombieHitReactions.h, _ragdoll.h). docs/gameplay/melee.md 5.3.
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
    void initSniperHit(Gear::Vec3 position, Gear::Vec3 direction);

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

// A hit on a zombie that's dead or not standing, behaviour 8 (0x98 bytes, the hit reaction's
// class under vtable 0x103243A8: the zombie's table's factory 0x10090DD0, or the default of
// 0x10252660; enter 0x10261620 = 0x10260650, update 0x10261E20): initialised by 0x10262780, which
// leaves the reaction unplayed (+0x7D / +0x7E cleared, no turn, +0x89 cleared), so the hit's damage
// and sounds count and the body keeps its pose. docs/gameplay/melee.md 5.3.
class BehaviourHitReactionDown final : public BehaviourHitReaction {
public:
    i32 id() const override { return 8; }

    // 0x10262780: +0x7C the paf's kill bit, +0x7D / +0x7E = 0, the paf copied (0x1006D230), +0x8B
    // and +0x89 cleared
    void initDown(const DamageInfo& paf) {
        kill_ = (paf.type >> 23) & 1;
        animate_ = false;
        genericB1_ = false;
        paf_ = paf;
        b8B_ = false;
        armourHit_ = false;
    }
};

// A hit that throws a zombie into its ragdoll, behaviour 9 (0xA0 bytes, the hit reaction's class
// under vtable 0x103243DC: the zombie's table's factory 0x10090DA0, or the defaults of 0x10254630
// and the finishing blow's kill 0x100991A0; enter 0x10261440, update 0x10261ED0): the hit's enter,
// then, when the combo animates, the action frozen and stopped, the body laid down (category 2) and
// handed to the ragdoll (+0x284, command 0x35) with the paf's impulse on the hit body (central, a
// shot's); it ends once the ragdoll rests after 1 s, or after 5 s. docs/gameplay/melee.md 5.3, 6;
// docs/formats/motion.md 5.3.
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

// An explosion's hit on a zombie, behaviour 0xF (0x98 bytes, the hit reaction's class under vtable
// 0x103244AC: the zombie's table's factory 0x10090D70, or the same class the dispatch makes without
// one, 0x10255510; enter 0x10260470, update 0x10261E20): a paf with the explosion bit 0x1000
// (rabbids::Effect_Explosion's pass: a grenade's, a mine's, an explosive zombie's), its direction
// made radial and its weapon type 0x12F, half the time (m_DamageExplosion_BurningProbability) the
// zombie set on fire, then the hit's enter, whose explosion branch throws the zombie (kills it) or
// pushes it, and cuts its limbs. docs/gameplay/zombie_types.md 6.4; docs/gameplay/gore.md 5.2.
class BehaviourHitExplosion final : public BehaviourHitReaction {
public:
    i32 id() const override { return 0xF; }

    // 0x10262500: +0x7C the paf's kill bit (0x800000), +0x7D set and +0x7E cleared, the paf copied
    // (0x1006D230), +0x8A cleared and +0x8B set, +0x90 and +0x89 cleared: 0x10262650 with b = 1
    void initExplosion(const DamageInfo& paf) { initHit(paf, true); }

    // 0x10260470
    void enter(bool resumed) override;
};

// 0x1025FC60 / 0x10346528: an independent, channel-free burn alongside the brain.
class BehaviourBurn final : public Behaviour {
public:
    i32 id() const override { return 0xA; }
    void init(const DamageInfo& paf) { paf_ = paf; } // 0x10262470
    void enter(bool resumed) override;
    i32 update(f32 dt, bool abort) override;

    // The DLL's exit (0x1019F8A0) is empty, including on abort.
private:
    DamageInfo paf_; // +8
    f32 duration_ = 0, damageClock_ = 0, afterDeath_ = 0; // +0x60..68
};

// 0x1025FB70 / 0x10324410: lethal burn tick and the burn death generic.
class BehaviourBurnDeath final : public BehaviourHit {
public:
    i32 id() const override { return 0xB; }
    void initBurn(const DamageInfo& paf) {
        paf_ = paf;
        kill_ = true;
    }

    void enter(bool resumed) override;
    void exit(bool aborted) override;
};

}  // namespace Rabbids
