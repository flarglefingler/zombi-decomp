// rabbids::BunnyActor: its body's loot (its object's rabbids::AI_InteractiveObjectCallback, +0xE5C):
// the items it's given and when it may be searched (docs/gameplay/loot.md 6).
#include "Rabbids/Zombies/BunnyActor/bunny_actor.h"

#include "Rabbids/Zombies/base_enemy_puppet.h"
#include "Rabbids/Library/class_registration.h"
#include <unordered_map>

#include "Rabbids/Gameplay/Loot/ai_interactive_object_callback.h"
#include "Rabbids/Gameplay/Loot/loot_trace.h"
#include "Rabbids/Library/interfaces.h"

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
    const core::Vec3 sight = object->sightGet();  // vt+0x2C
    loot_->basesSet(fakePlayerZombie_ ? finishPoint : object->posGet(), sight);  // 0x10098800
    BaseEnemy_Puppet* p = body();
    const bool down = p && (p->category(2) || p->category(1));

    // The serum callback's timed message (vt+0xE0) takes precedence.
    const bool lootable = !alive() && !decaying_ && (!m_RadarJammer_Enabled || jammerDeathHandled_) && down &&
                          m_takeSerumCallback->busyValue() < 0.0f;
    if (loot_trace::on()) {
        // ZD_LOOT_TRACE: a body's lootable state and what it's made of, when it changes
        const u32 key = (alive() ? 1u : 0u) | (decaying_ ? 2u : 0u) | (down ? 4u : 0u) | (lootable ? 8u : 0u) |
                        (p && p->ragdollFull() ? 16u : 0u) | (loot_->enterCallback().inUse() ? 32u : 0u);
        static std::unordered_map<const BunnyActor*, u32> last;
        auto [it, fresh] = last.try_emplace(this, ~0u);

        if (it->second != key) {
            it->second = key;
            const core::Vec3 at = object->posGet();
            loot_trace::line("body %08X (serial %u) at %.3f,%.3f,%.3f: lootable %d (alive %d decaying %d down %d "
                             "serum-busy %d jammer-ok %d) ragdoll-full %d loot in use %d, modifier applied %d",
                             object->saveKeyGet(), object->debugSerialGet(), f64(at.x), f64(at.y), f64(at.z),
                             lootable ? 1 : 0, alive() ? 1 : 0, decaying_ ? 1 : 0, down ? 1 : 0,
                             m_takeSerumCallback->busyValue() < 0.0f ? 0 : 1,
                             (!m_RadarJammer_Enabled || jammerDeathHandled_) ? 1 : 0, p && p->ragdollFull() ? 1 : 0,
                             loot_->enterCallback().inUse() ? 1 : 0, doctor_ ? -1 : (lootable ? 1 : 0));
        }
    }

    if (!doctor_) g_AIFunctionTable->MDF_ControlApplySet(loot_->modifier, lootable ? 1 : 0);
    if (lootable && !fakePlayerZombie_ && p->ragdollFull()) {
        // The corpse's point at the bone's height over the object (its m_PositionGlobal, x and y 0)
        core::Mat4 m;
        g_AIFunctionTable->SKL_GlobalGet(p->skeleton(), i64(kLootBone), &m);  // the actor's +0xE9C
        const f32 dz = m.at(2, 3) - object->posGet().z;
        loot_->pointOffsetSet({0.0f, 0.0f, dz});  // 0x100986E0
    }

    finishOn = finishOn && !loot_->enterCallback().inUse();  // 0x10161CB0
    return lootable;
}

}  // namespace rabbids
