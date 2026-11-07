// rabbids::BunnyActor: its body's loot (its object's rabbids::AI_InteractiveObjectCallback, +0xE5C):
// the items it's given and when it may be searched (docs/gameplay/loot.md 6).
#include "rabbids/bunny/bunny_actor.h"

#include "rabbids/bunny/base_enemy_puppet.h"
#include "rabbids/class_registration.h"
#include "rabbids/gpe/loot/ai_interactive_object_callback.h"
#include "rabbids/interfaces.h"

namespace rabbids {

namespace {
constexpr u32 kLootBone = 0x1630ABF4;  // a corpse's point's height
constexpr i32 kBolt = 0x68;             // a crossbow round
}  // namespace

void BunnyActor::boltLootAdd() {
    // 0x10260BAF: +0xE90 up, a bolt into the loot (+0xE5C's vt+0x54)
    ++boltLootCount_;
    if (loot_) loot_->add(kBolt, 1);
}

void BunnyActor::boltLootRemove(i32 count) {
    // 0x100985A0: one retained projectile destroyed per removed round, bounded by +0xE90.
    for (; count != 0; --count) {
        if (boltLootCount_ == 0) continue;
        if (BaseEnemy_Puppet* puppet = body()) puppet->effects().projectileRemove();
        --boltLootCount_;
    }
}

void BunnyActor::lootAdd(i32 type, i32 count) {
    // 0x10095380 (0x10093150 on its object, vt+0x54)
    if (AI_InteractiveObjectCallback* c = instanceOf<AI_InteractiveObjectCallback>(object)) c->add(type, count);
}

bool BunnyActor::lootRefresh(const core::Vec3& finishPoint, bool& finishOn) {
    // 0x1009A930's loot part (the game flags' bit 6, the versus modes': T18, 0)
    if (!loot_ || !object) return false;
    const core::Vec3 sight = object->zd_SightGet();  // vt+0x2C
    loot_->basesSet(fakePlayerZombie_ ? finishPoint : object->zd_PosGet(), sight);  // 0x10098800
    BaseEnemy_Puppet* p = body();
    const bool down = p && (p->category(2) || p->category(1));
    // The serum callback's timed message (vt+0xE0) takes precedence.
    const bool lootable = !alive() && !decaying_ && (!jammer_ || jammerDeathHandled_) &&
                          down && serum_->busyValue() < 0.0f;
    if (!doctor_) g_AIFunctionTable->MDF_ControlApplySet(loot_->modifier, lootable ? 1 : 0);
    if (lootable && !fakePlayerZombie_ && p->ragdollFull()) {
        // The corpse's point at the bone's height over the object (its m_PositionGlobal, x and y 0)
        core::Mat4 m;
        g_AIFunctionTable->SKL_GlobalGet(p->skeleton(), i64(kLootBone), &m);  // the actor's +0xE9C
        const f32 dz = m.at(2, 3) - object->zd_PosGet().z;
        loot_->pointOffsetSet({0.0f, 0.0f, dz});  // 0x100986E0
    }
    finishOn = finishOn && !loot_->enterCallback().inUse();  // 0x10161CB0
    return lootable;
}

}  // namespace rabbids
