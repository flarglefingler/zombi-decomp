#include "rabbids/behaviours/bunny/behaviour_hit_reaction_ragdoll.h"

#include <cmath>

#include "rabbids/entity/actor_detector.h"
#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/interfaces.h"

namespace rabbids {

void zd_BehaviourHitReactionRagdoll::enter(bool resumed) {
    // 0x10261440
#pragma clang fp contract(off)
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
    enemy->categorySet(2);              // vt+0x120
    enemy->ragdollUsedSet(true);        // +0x284 = 1
    enemy->ragdollCommand(0x35, 0.0f);  // 0x10276080

    // The paf's first record's body (its kind's MOTION component, its part's body) pushed through
    // its centre (vt+0x30, a shot's, woken) by the paf's impulse along its direction, whose z
    // between −0.9 and 0 is taken as 0
    if (paf_.parts.empty()) return;
    const zd_PafBodyPart& r = paf_.parts[0];
    zd_MDF* motion = g_AIFunctionTable->OBJ_MDFGet(enemy->object, 0x44, r.kind());
    if (!motion) return;
    physics::zd_Body* body = g_physics_Interface->zd_EntityGet(motion)->zd_BodyGet(u32(r.part()));
    if (!body) return;
    const f32 x = paf_.dir.x, y = paf_.dir.y;
    f32 z = paf_.dir.z;
    if (z < 0.0f && -0.9f < z) z = 0.0f;
    const f32 k = 1.0f / std::sqrt(y * y + x * x + z * z);
    const f32 j = paf_.impulse;
    const core::Vec3 impulse{j * (k * x), j * (k * y), j * (k * z)};

    body->zd_ImpulseApply(&impulse, true, true);
}

i32 zd_BehaviourHitReactionRagdoll::update(f32 dt, bool abort) {
    // 0x10261ED0
    restTime_ = restTime_ - dt;
    if (0.0f <= -restTime_) restTime_ = 0.0f;
    maxTime_ = maxTime_ - dt;
    if (0.0f <= -maxTime_) maxTime_ = 0.0f;
    if (abort) return kAborted;
    const Puppet* p = owner_->enemyPuppet();
    const bool rests = p && p->atRest();  // vt+0xB4 (0x1008D780)
    if ((!p || !rests || restTime_ != 0.0f) && maxTime_ != 0.0f) return kRunning;

    return kDone;
}

}  // namespace rabbids
