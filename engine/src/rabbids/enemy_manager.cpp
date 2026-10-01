#include "rabbids/enemy_manager.h"

#include "rabbids/actor.h"
#include "rabbids/ai_manager.h"
#include "rabbids/interfaces.h"

namespace rabbids {

void EnemyManager::actorsWithin(core::Vec3 position, f32 range, std::vector<Entity*>& out) const {
    // 0x10291D10
#pragma clang fp contract(off)
    out.clear();
    const f32 r2 = range * range;
    for (const Enemy& e : alive_) {
        if (!e.modifier) continue;
        auto* a = dynamic_cast<Actor*>(g_ai_EngineInterface->zd_ModelGet(e.modifier));
        if (!a) continue;
        const core::Vec3 p = a->object->zd_PosGet();
        if ((position.x - p.x) * (position.x - p.x) + (position.y - p.y) * (position.y - p.y) < r2) out.push_back(a);
    }
}

EnemyManager::EnemyManager(const reflx::View&) {}

EnemyManager::~EnemyManager() {
    if (AIManager* m = AIManager::instance(); m && m->enemies() == this) m->enemiesSet(nullptr);
}

void EnemyManager::zd_Init() {
    if (AIManager* m = AIManager::instance()) m->enemiesSet(this);
}

EnemyManager* EnemyManager::instance() {
    const AIManager* m = AIManager::instance();
    return m ? m->enemies() : nullptr;
}

void EnemyManager::registerEnemy(zd_OBJ* object, i32 type, bool playerZombie) {
    // 0x10291350
    if (!object || type == -1) return;
    alive_.push_back({object, g_AIFunctionTable->OBJ_MDFGet(object, 0x45, 0), object->zd_PosGet(), 1});  // 0x10293DE0
    if (!playerZombie && type >= 0 && type < 32) typeCounts_[type]++;
    registrations_++;
}

}  // namespace rabbids
