#include "rabbids/behaviours/behaviour_hit_surface.h"

#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/entity/actor.h"
#include "rabbids/puppet/puppet.h"

namespace rabbids {

namespace {
constexpr u32 kSpine = 0x530EC1CB;       // the hit effect's bone
constexpr i32 kEnemyHitGeneric = 0x80019;  // BunnyPuppet's vt+0x1BC (0x1008D700) answers it
}  // namespace

void zd_BehaviourHitSurface::initSurface(f32 damage, Entity* sender) {
    // 0x10262900 (the base's constructor, 0x1025FCC0, made the paf: type 0, direction (0, 1, 0))
    init(damage, 0.0f, 0, false, true, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, -1,
         sender ? sender->handle() : zd_EntityHandle{});
}

void zd_BehaviourHitSurface::enter(bool resumed) {
    // 0x10261830
    zd_BehaviourAction::enter(resumed);      // 0x1000E600
    deathGeneric_ = owner_->deathGeneric();  // vt+0x144
    apply();                                 // 0x1025FDE0
    auto* enemy = dynamic_cast<BaseEnemy_Puppet*>(owner_->enemyPuppet());  // vt+0xA4
    Puppet* p = puppet();                    // vt+0x94(0)
    if (!p || !p->category(0)) return;
    if (animate_) {
        if (!enemy) return;
        playGeneric(kEnemyHitGeneric, false, false);  // 0x1000EC20
    }

    if (enemy)
        enemy->effects().hitEffect(paf_.pos, paf_.dir, paf_.damage, paf_.type, paf_.weaponType, 1, kSpine, false);
}

}  // namespace rabbids
