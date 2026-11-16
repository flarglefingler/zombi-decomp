#include "Rabbids/Behaviours/behaviour_hit_landing.h"

#include "Rabbids/Zombies/base_enemy_puppet.h"
#include "Rabbids/Entity/actor.h"
#include "Rabbids/Puppet/puppet.h"

namespace rabbids {

void BehaviourHitLanding::configure(bool quiet, f32 damage, f32 impulse, core::Vec3 normal, core::Vec3 surfaceVelocity,
                                    f32 height) {
    // 0x102627C0: a landing supplies no attacker, weapon or contact position.
    init(damage, impulse, 0, false, true, {}, {0, 1, 0}, -1, {});
    normal_ = normal;
    surfaceVelocity_ = surfaceVelocity;
    height_ = height;
    quiet_ = quiet;
}

void BehaviourHitLanding::enter(bool resumed) {
    // 0x10261630: common hit bookkeeping, then the front/back landing generic.
    BehaviourHit::enter(resumed);
    Puppet* p = puppet();
    if (!p) return;
    sight_ = p->object->sightGet();
    const bool front = core::dot(surfaceVelocity_, sight_) >= 0;
    const f32 health = owner_->healthOf(false);
    if (!p->ragdollFull()) {
        generic_ = quiet_ ? -1 : 0x8002C + i32(front);
        b1_ = false;
        b2_ = false;
        if (generic_ != -1) playGeneric(generic_, false, false);
    } else {
        p->categorySet(2);
    }

    if (health == 0)
        if (auto* enemy = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet()))
            enemy->effects().splash(enemy->position(), normal_ * -1.0f, false);
}

}  // namespace rabbids
