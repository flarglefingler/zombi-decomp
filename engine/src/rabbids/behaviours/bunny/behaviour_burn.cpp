#include "rabbids/behaviours/bunny/behaviour_burn.h"

#include <algorithm>

#include "rabbids/behaviours/bunny/behaviour_hit_reaction_down.h"
#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/entity/actor.h"

namespace rabbids {

void zd_BehaviourBurn::enter(bool) {
    // 0x10260270: +0x238, +0x244, +0x23C copied, then vt+0xA4's VFX.
    duration_ = owner_->burnDuration();
    damageClock_ = owner_->burnDamageTimer();
    afterDeath_ = owner_->burnDurationAfterDeath();
    if (auto* p = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet())) p->effects().burnStart();
}

i32 zd_BehaviourBurn::update(f32 dt, bool abort) {
    // 0x102619A0. No immediate damage on ignition. The after-death timer only
    // runs when already dead at the start of this update.
    if (abort) return kAborted;
    duration_ = std::max(0.0f, duration_ - dt);
    damageClock_ = std::max(0.0f, damageClock_ - dt);
    const bool dead = owner_->healthOf(false) <= 0;

    if (dead)
        afterDeath_ = std::max(0.0f, afterDeath_ - dt);
    else if (damageClock_ == 0) {
        if (paf_.weaponType != 0x52) paf_.weaponType = -1;
        paf_.type = 0x200;
        paf_.damage = owner_->burnDamageAmount();
        paf_.pos = owner_->object->zd_PosGet();
        paf_.dir = {0, 0, -1};
        paf_.parts.clear();
        zd_BehaviourHandle hit;
        if (owner_->healthOf(false) <= paf_.damage) {
            auto b = std::make_unique<zd_BehaviourBurnDeath>();
            b->initBurn(paf_);
            owner_->startDirect(hit, std::move(b));
        } else {
            auto b = std::make_unique<zd_BehaviourHitReactionDown>();
            b->initDown(paf_);
            owner_->startDirect(hit, std::move(b));
            damageClock_ = owner_->burnDamageTimer();
        }
    }

    if (afterDeath_ != 0 && duration_ != 0) return kRunning;
    if (dead) owner_->reviveSet(false);
    if (auto* p = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet())) p->effects().burnStop();
    return kDone;
}

void zd_BehaviourBurnDeath::enter(bool resumed) {
    // 0x102602B0. The common hit enter is exactly its first three calls.
    zd_BehaviourHit::enter(resumed);
    owner_->reviveSet(false);
    auto* p = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());
    if (p) {
        p->effects().burnStart();
        if (p->ragdollAllowed()) {
            p->ragdollFlagsSet(true, true);
            p->ragdollCommand(0x32, 0);
            p->ragdollCommand(0x33, 1);
        }
    }

    playGeneric(0x10001B, false, true);
    if (p) p->categorySet(2);
}

void zd_BehaviourBurnDeath::exit(bool aborted) {
    // 0x102618E0: action cleanup, then the burn's material/particle transition.
    zd_BehaviourAction::exit(aborted);
    if (auto* p = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet())) p->effects().burnStop();
}

} // namespace rabbids
