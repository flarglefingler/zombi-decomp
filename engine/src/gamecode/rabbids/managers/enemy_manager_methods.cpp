// rabbids::EnemyManager's script methods (registration 0x10293ED0, right after its class): what
// the level scripts ask of the enemies (docs/gameplay/flow/scripts.md 2). Each thunk (0x102907E0...)
// calls its body on the instance (+0x1C back to the class).

#include "rabbids/managers/enemy_manager.h"
#include "rabbids/scripts/methods.h"

namespace rabbids {

namespace {
i32 enemiesCountGet(ai::Model* instance, const reflx::zd_MethodParams*) {
    // EnemiesCountGet (0x102907E0 -> 0x10291990): the alive list's count (+0x16C, the +0x164 list's
    // +8); no parameters
    auto* m = dynamic_cast<EnemyManager*>(instance);
    return m ? i32(m->alive().size()) : 0;
}

// The registration's order (0x10293ED0), of the mirrored ones. [I] EnemiesZombiSeePlayer
// (0x10290870), EnemiesZombiGrabPlayer (0x10290810), EnemiesZombiLastOneIsDead (0x10290840) and
// Exec_RemoveAllPlayerZombies (0x102908A0) aren't registered yet
reflx::zd_Method g_methods[] = {
    {"EnemiesCountGet", 0, 0, &enemiesCountGet},
};
}  // namespace

void EnemyManager::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
