#include "rabbids/behaviour_hit_reaction_ragdoll.h"

#include <cmath>

#include "rabbids/actor_detector.h"
#include "rabbids/base_enemy_puppet.h"

namespace rabbids {

void zd_BehaviourHitReactionRagdoll::enter(bool resumed) {
    // 0x10261440
    restTime_ = 1.0f;
    maxTime_ = 5.0f;
    zd_BehaviourHitReaction::enter(resumed);  // 0x10260650
    if (!comboAnimate_) return;
    Puppet* p = owner_->puppet();
    const i32 action = p ? p->actions().action() : -1;  // +0xE8
    if (p) p->actions().speedSet(action, 0.0f);  // 0x1025BF00 -> 0x102735D0
    if (p) p->stopAction(action);                // 0x1025BFC0
    auto* enemy = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());  // vt+0xA4
    if (!enemy) return;
    if (enemy->category(6))
        if (auto* d = dynamic_cast<ActorDetector*>(owner_)) d->omniscientSet(1, -1.0f);  // vt+0x150
    enemy->categorySet(2);               // vt+0x120
    enemy->ragdollFlagsSet(false, true); // +0x284 = 1 (+0x283 kept)
    enemy->ragdollCommand(0x35, 0.0f);   // 0x10276080
    // (The paf's first record's body (its kind's MOTION component, its part's body) pushed by the
    // impulse along the direction, its z kept from −0.9 to 0 at 0, through the body's vt+0x30. [I]
    // MOTION isn't simulated: not mirrored)
}

i32 zd_BehaviourHitReactionRagdoll::update(f32 dt, bool abort) {
    // 0x10261ED0
    restTime_ = restTime_ - dt;
    if (0.0f <= -restTime_) restTime_ = 0.0f;
    maxTime_ = maxTime_ - dt;
    if (0.0f <= -maxTime_) maxTime_ = 0.0f;
    if (abort) return kAborted;
    const Puppet* p = owner_->enemyPuppet();
    // vt+0xB4 (0x1008D780): the body's speed (vt+0xAC, +0x264) at most 1e-7; [I] with +0x282 (never
    // set here) the ragdoll's rest would be asked of MOTION
    const bool rests = p && std::fabs(p->animationSpeed()) <= 1e-07f;
    if ((!p || !rests || restTime_ != 0.0f) && maxTime_ != 0.0f) return kRunning;
    return kDone;
}

}  // namespace rabbids
