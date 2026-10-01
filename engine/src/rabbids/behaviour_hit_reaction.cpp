#include "rabbids/behaviour_hit_reaction.h"

#include <map>

#include "rabbids/actor_detector.h"
#include "rabbids/puppet.h"

namespace rabbids {

namespace {
constexpr u32 kSpine = 0x530EC1CB, kHead = 0x07C159A2, kLeftLeg = 0x060DF401, kRightLeg = 0x863D09FC;
constexpr u32 kLeftForeArm = 0x89B93A80, kRightForeArm = 0x7257A1AA;
}  // namespace

u32 zd_PafBone(const std::vector<zd_PafBodyPart>& parts) {
    // 0x102668E0: the table of 11, the counts by bone (zero), the most counted of the records of
    // kind 1 (flags & 6 == 2) whose part is in the table, the first to reach a count winning
    static const u32 kBones[11] = {kSpine, kRightLeg, kLeftLeg, kLeftLeg, kRightLeg, kSpine,
                                   kHead,  kLeftForeArm, kLeftForeArm, kRightForeArm, kRightForeArm};
    std::map<u32, u32> counts;
    u32 best = 0, bone = kSpine;
    for (const zd_PafBodyPart& p : parts) {
        if ((p.flags & 6) != 2) continue;
        const u32 part = u32(p.flags) >> 3;
        if (part >= 11) continue;
        const u32 n = ++counts[kBones[part]];
        if (best < n) {
            best = n;
            bone = kBones[part];
        }
    }
    return bone;
}

void zd_BehaviourHitReaction::enter(bool resumed) {
    // 0x10260650
    Puppet* first = puppet();                      // the puppet's vt+0x94(0)
    const Puppet* enemy = owner_->enemyPuppet();   // vt+0xA4: a zombie's puppet, none for the player
    // An enemy hit on the ground (category 6) sees everything (the detector's vt+0x150(1, -1))
    if (first && first->category(6))
        if (auto* d = dynamic_cast<ActorDetector*>(owner_)) d->omniscientSet(1, -1.0f);
    const bool explosion = (paf_.type >> 12) & 1;
    // The bone: the head with +0x8A; else the spine, or the records' for an enemy (not a push).
    // [I] An explosion's (0x10254B90, 0x10254A90, 0x102673F0) isn't mirrored
    bone_ = kSpine;
    if (!explosion && enemy && !(paf_.type & 0x8000)) bone_ = zd_PafBone(paf_.parts);
    head_ = bone_ == kHead;
    leg_ = (bone_ == kLeftLeg || bone_ == kRightLeg) && first && first->category(0);
    // (The armour by the zombie's +0x4F8 flags with +0x88, the armoured parts' factor: [I] no
    // special zombie here, none)
    armourHit_ = false;
    f32 graded = paf_.damage;  // the combo grades the damage before the headshot's multiplier
    if (!armourHit_ || explosion) {
        if (head_) {
            if (!(paf_.type & 0x100000)) paf_.damage = graded * owner_->headshotMultiplier();  // +0x1C0
            // (the zombie's rage, 0x10098340: +0xE40 += 1 / its rage's headshots: [I] the brain's,
            // not mirrored)
        }
    }
    damageApplied_ = paf_.damage;
    const bool wasDead = owner_->healthOf(head_) == 0.0f;
    zd_BehaviourAction::enter(resumed);           // 0x1000E600
    deathGeneric_ = owner_->deathGeneric();       // vt+0x144
    apply();                                      // 0x1025FDE0
    down_ = owner_->healthOf(head_) == 0.0f;
    const bool fatal = explosion || wasDead;
    comboAnimate_ = true;
    level_ = owner_->comboGrade(graded, fatal, down_, comboAnimate_);  // 0x10254900
    animate_ = animate_ && comboAnimate_;
    // (the rest, the next package's: the leg fall, the stance categories, the player's anxious
    // voice near, the reaction's generic action and sounds, the impulse and the blood)
}

}  // namespace rabbids
