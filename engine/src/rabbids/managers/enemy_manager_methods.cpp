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

// The music players' tests' parameters {m_Inverse, m_Delai} (class 0x664493D1, 8 bytes), decoded once
// into the trigger (+0x78) by 0x10290750. (The cue-stock path, param[2] 0xA423B612, reads the stock's
// words 0 and 5: not taken, the view is always a trigger's)
struct InverseDelay {
    bool inverse = false;
    f32 delay = 0;
};

const InverseDelay* inverseDelay(const reflx::zd_MethodParams* p) {
    const reflx::View* v = methodParams(p);
    const ai::Trigger* t = ai::Trigger::from(p);
    if (!v || !t) return nullptr;
    return &t->state<InverseDelay>([v] {
        InverseDelay s;
        s.inverse = v->i32Field("m_Inverse").value_or(v->boolField("m_Inverse").value_or(false) ? 1 : 0) != 0;
        s.delay = v->f32Field("m_Delai").value_or(0.0f);
        return s;
    });
}

i32 enemiesZombiSeePlayer(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // EnemiesZombiSeePlayer (0x10290870 -> 0x10291A30): an aware or attacking zombie in the stress
    // range (+0x274 not 0); inverted, none and for m_Delai seconds at least (+0x234)
    auto* m = dynamic_cast<EnemyManager*>(instance);
    const InverseDelay* s = inverseDelay(p);
    if (!m || !s) return 0;
    if (s->inverse) return (m->maxState() == 0 && s->delay <= m->calm()) ? 1 : 0;

    return m->maxState() != 0 ? 1 : 0;
}

i32 enemiesZombiGrabPlayer(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // EnemiesZombiGrabPlayer (0x10290810 -> 0x102919A0): one attacking in the range (+0x274 2);
    // inverted, not and for m_Delai seconds without an aware one (the same +0x234)
    auto* m = dynamic_cast<EnemyManager*>(instance);
    const InverseDelay* s = inverseDelay(p);
    if (!m || !s) return 0;
    if (s->inverse) return (m->maxState() != 2 && s->delay <= m->calm()) ? 1 : 0;

    return m->maxState() == 2 ? 1 : 0;
}

i32 enemiesZombiLastOneIsDead(ai::Model* instance, const reflx::zd_MethodParams*) {
    // EnemiesZombiLastOneIsDead (0x10290840 -> 0x10291A20): the followed threat's state (+0x160) is
    // 3, dead; no parameters read
    auto* m = dynamic_cast<EnemyManager*>(instance);
    return m && m->trackedState() == 3 ? 1 : 0;
}

i32 removeAllPlayerZombies(ai::Model* instance, const reflx::zd_MethodParams*) {
    // Exec_RemoveAllPlayerZombies (0x102908A0 -> 0x10291AB0): no parameters read; 1
    if (auto* m = dynamic_cast<EnemyManager*>(instance)) m->playerZombiesRemove();
    return 1;
}

// The registration's order (0x10293ED0)
reflx::zd_Method g_methods[] = {
    {"EnemiesCountGet", 0, 0, &enemiesCountGet},
    {"EnemiesZombiGrabPlayer", 0, 0, &enemiesZombiGrabPlayer},
    {"EnemiesZombiLastOneIsDead", 0, 0, &enemiesZombiLastOneIsDead},
    {"EnemiesZombiSeePlayer", 0, 0, &enemiesZombiSeePlayer},
    {"Exec_RemoveAllPlayerZombies", 0, 0, &removeAllPlayerZombies},  // 0x102908A0
};
}  // namespace

void EnemyManager::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
