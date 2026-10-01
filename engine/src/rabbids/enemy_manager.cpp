#include "rabbids/enemy_manager.h"

#include "rabbids/ai_manager.h"

namespace rabbids {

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
    alive_.push_back({object, object->zd_PosGet(), 1});  // 0x10293DE0
    if (!playerZombie && type >= 0 && type < 32) typeCounts_[type]++;
    registrations_++;
}

}  // namespace rabbids
