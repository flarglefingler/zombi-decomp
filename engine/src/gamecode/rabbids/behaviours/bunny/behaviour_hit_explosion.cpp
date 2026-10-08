#include "rabbids/behaviours/bunny/behaviour_hit_explosion.h"

#include <cmath>

#include "rabbids/entity/actor.h"

namespace rabbids {

void zd_BehaviourHitExplosion::enter(bool resumed) {
    // 0x10260470
#pragma clang fp contract(off)
    // The direction from the explosion to the actor's object, when they're apart
    const core::Vec3 p = owner_->object->zd_PosGet();  // vt+0x18
    const f32 x = p.x - paf_.pos.x, y = p.y - paf_.pos.y, z = p.z - paf_.pos.z;
    if (0.0001f < std::fabs(x) || 0.0001f < std::fabs(y) || 0.0001f < std::fabs(z)) {
        const f32 k = 1.0f / std::sqrt(y * y + x * x + z * z);
        paf_.dir = {k * x, k * y, k * z};
    }
    if (paf_.weaponType != 0x52) paf_.weaponType = 0x12F;
    // Set on fire with m_DamageExplosion_BurningProbability (0x10254B40): vt+0x118(paf, 1).
    // [I] The burn (0x10095920, behaviour 10) isn't mirrored (zombie_types.md 12, with the
    // molotov's): only the generator's draw is made
    (void)owner_->burnDraw();
    // (the kill statistic by the zombie's type, 0x102E1280: telemetry, not mirrored)
    zd_BehaviourHitReaction::enter(resumed);  // 0x10260650
}

}  // namespace rabbids
