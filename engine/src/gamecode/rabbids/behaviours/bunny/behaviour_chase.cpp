#include "rabbids/behaviours/bunny/behaviour_chase.h"

#include <cmath>

#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/bunny/bunny_actor.h"

namespace rabbids {

i32 zd_BehaviourChase::update(f32 dt, bool abort) {
    // 0x100A0B90
#pragma clang fp contract(off)
    const i32 r = zd_BehaviourPathMove::update(dt, abort);
    Entity* target = command_.targetEntity();
    auto* a = dynamic_cast<BunnyActor*>(owner_);
    if (a && target) a->chaseFlagSet(target, complete_);  // 0x10258C20
    BaseEnemy_Puppet* p = puppet();
    if (!p || command_.targetType != 3 || !target || !a) return kFailed;
    const core::Vec3 ap = a->object->zd_PosGet();
    const core::Vec3 tp = target->object->zd_PosGet();
    const f32 x = tp.x - ap.x, y = tp.y - ap.y, z = tp.z - ap.z;
    f32 d = 0.0f;
    if (0.001f < std::fabs(x) || 0.001f < std::fabs(y) || 0.001f < std::fabs(z)) d = std::sqrt(y * y + x * x + z * z);
    const i32 cat = p->speedCategory();  // +0x944
    speedCategory_ = cat;
    if (d < a->aggressiveRadius())
        speedCategory_ = 2;
    else if (a->normalRadius() < d)
        speedCategory_ = 1;
    if (speedCategory_ != cat && p->speedCategorySet(speedCategory_)) {
        // The first switch to 2 near a playable target off its screen (CAM_View3Dto2D through the
        // player's camera; the target's third-person puppet, vt+0x94(2), counts as off), unless the
        // game flag bit 6 with an actor of type 0x23: voice item 7 (0x10274E90). [I] Not mirrored:
        // CAM_View3Dto2D isn't implemented.
    }
    return r;
}

}  // namespace rabbids
