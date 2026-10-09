// rabbids::AI_Spawner_Template's script methods (registration 0x1023DEF0): what the level scripts
// ask of a spawner and do to its zombie (docs/gameplay/zombies.md 3.1; docs/gameplay/flow/scripts.md
// 2). Each thunk (0x1023C390...) calls its body on the instance (+0x1C back to the class).

#include "rabbids/behaviours/bunny/behaviour_generic_action.h"
#include "rabbids/bunny/ai_spawner_template.h"
#include "rabbids/bunny/bunny_actor.h"
#include "rabbids/bunny/bunny_controller.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/scripts/methods.h"

namespace rabbids {

namespace {
// OBJ_MDFGet(object, 0x45, 0) and ai::EngineInterface vt+0x2C: the object's first AI instance
ai::Model* firstInstance(zd_OBJ* o) {
    if (!o) return nullptr;
    zd_MDF* m = g_AIFunctionTable->OBJ_MDFGet(o, 0x45, 0);
    return m ? g_ai_EngineInterface->zd_ModelGet(m) : nullptr;
}

// DAT_10389DA0: a command as its constructor makes it (0x1000CBA0, the DLL's static initializer
// 0x103066C0)
const zd_EntityCommand& noCommand() {
    static const zd_EntityCommand c{};
    return c;
}
}  // namespace

void AI_Spawner_Template::perceptionChange(i32 mode, f32 duration) {
    // 0x1023CA30
    if (BunnyActor* z = liveZombie()) {
        z->omniscientSet(mode, duration);  // vt+0x150
        return;
    }
    perceptionPending_ = true;
    perceptionMode_ = mode;
    perceptionDuration_ = duration;
}

bool AI_Spawner_Template::statusIs(i32 value) {
    // 0x1023D8F0
    post();  // 0x1023DBF0
    return status_ == value || (value == 1 && status_ == 2);
}

bool AI_Spawner_Template::zombieRemove() {
    // 0x1023CCF0
    zd_OBJ* o = zombieObject();
    if (!o) return false;
    g_AIFunctionTable->OBJ_DestroyRequest(o);
    return true;
}

bool AI_Spawner_Template::sleeperWake() {
    // 0x1023CDF0 (an instance that isn't a zombie: [I] C++'s class test; the DLL calls 0x100963E0 on
    // whatever the first instance is, always a BunnyActor in the data's zombies)
    auto* z = dynamic_cast<BunnyActor*>(firstInstance(zombieObject()));
    return z && z->sleeperWake();
}

bool AI_Spawner_Template::zombieHasTarget() const {
    // 0x1023D960: status not −1, the reference resolving, +0x14C, then 0x10096700 (the brain's +0x5C,
    // a new reference released after the test) resolving
    if (status_ == -1 || !zombieObject() || !zombie_) return false;
    const zd_BunnyController* c = zombie_->controller();
    zd_OBJRef* t = c ? c->targetRef() : nullptr;
    return t && g_AIFunctionTable->SCR_ObjRefResolve(t);
}

bool AI_Spawner_Template::screamForce() {
    // 0x1023CD30: his attacker (+0x410) the first live player's actor's object (0x102DB660, max 4;
    // its +0x44's +0x1C), none for an actor-less one, and the scream forced (+0xCED)
    BunnyActor* z = liveZombie();
    if (!z || !z->screamer()) return false;  // +0xCEC
    PlayerManager* pm = PlayerManager::instance();
    zd_Player* first = nullptr;
    for (int i = 0; pm && i < 4 && !first; i++)
        if (zd_Player* p = pm->slot(i); p && p->state == 0 && p->actor) first = p;  // 0x1019A080
    if (!first) return false;
    z->screamForcedSet(first->actor->object ? g_AIFunctionTable->OBJ_ObjRefGet(first->actor->object) : nullptr);
    return true;
}

void AI_Spawner_Template::animationPlay(i32 generic) {
    // 0x1023CC20: behaviour 0x51 (0x1023BFD0: the table's factory, else a generic action of that id,
    // vt 0x103242A4) set to the generic action until it ends (0x10263860(generic, −1, DAT_10389DA0,
    // 0, 1, 0)), started directly (0x10253F60), the handle let go (0x10024360)
    auto* a = dynamic_cast<Actor*>(firstInstance(zombieObject()));
    if (!a) return;
    std::unique_ptr<zd_BehaviourGenericAction> b;
    std::unique_ptr<zd_Behaviour> made = a->behaviourTable().create(0x51);
    if (auto* g = dynamic_cast<zd_BehaviourGenericAction*>(made.get())) {
        made.release();
        b.reset(g);
    } else {
        b = std::make_unique<zd_BehaviourGenericAction>(0x51);
    }
    b->configure(generic, -1, noCommand(), false, true, 0.0f);
    zd_BehaviourHandle h;
    a->startDirect(h, std::move(b));
    h.release();
}

namespace {
AI_Spawner_Template* spawner(ai::Model* instance) { return dynamic_cast<AI_Spawner_Template*>(instance); }

i32 changePerception(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_ChangeZombiPerception (0x1023C390 -> 0x1023CA30) {m_VisionCapacity, m_DurationOnlyForOmniscient}: 0
    AI_Spawner_Template* s = spawner(instance);
    const reflx::View* v = methodParams(p);
    if (s && v)
        s->perceptionChange(v->i32Field("m_VisionCapacity").value_or(0),
                            v->f32Field("m_DurationOnlyForOmniscient").value_or(0.0f));
    return 0;
}

i32 statusGet(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Test_SpawnerTemplateStatusGet (0x1023C540 -> 0x1023D8F0) {m_Value}
    AI_Spawner_Template* s = spawner(instance);
    const reflx::View* v = methodParams(p);
    return s && v && s->statusIs(v->i32Field("m_Value").value_or(0)) ? 1 : 0;
}

i32 hasTarget(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Test_ZombieHasTarget (0x1023C570 -> 0x1023D960) {m_Invert}
    AI_Spawner_Template* s = spawner(instance);
    const reflx::View* v = methodParams(p);
    if (!s || !v) return 0;
    const bool has = s->zombieHasTarget();
    return (v->boolField("m_Invert").value_or(false) ? !has : has) ? 1 : 0;
}

i32 removeZombie(ai::Model* instance, const reflx::zd_MethodParams*) {
    // Exec_RemoveSpawnedZombie (0x1023C420 -> 0x1023CCF0)
    AI_Spawner_Template* s = spawner(instance);
    return s && s->zombieRemove() ? 1 : 0;
}

i32 wakeUpSleeper(ai::Model* instance, const reflx::zd_MethodParams*) {
    // Exec_WakeUpSleeper (0x1023C480 -> 0x1023CDF0)
    AI_Spawner_Template* s = spawner(instance);
    return s && s->sleeperWake() ? 1 : 0;
}

i32 playAnimation(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_PlayAnimation (0x1023C3F0 -> 0x1023CC20) {m_Anim}: 1
    AI_Spawner_Template* s = spawner(instance);
    const reflx::View* v = methodParams(p);
    if (!s || !v) return 0;
    s->animationPlay(v->i32Field("m_Anim").value_or(0));
    return 1;
}

i32 forceScream(ai::Model* instance, const reflx::zd_MethodParams*) {
    // Exec_Screamer_ForceScream (0x1023C450 -> 0x1023CD30)
    AI_Spawner_Template* s = spawner(instance);
    return s && s->screamForce() ? 1 : 0;
}

// The registration's order (0x1023DEF0), of the mirrored ones
reflx::zd_Method g_methods[] = {
    {"Test_SpawnerTemplateStatusGet", 0, 0, &statusGet},
    {"Test_ZombieHasTarget", 0, 0, &hasTarget},
    {"Exec_RemoveSpawnedZombie", 0, 0, &removeZombie},
    {"Exec_ChangeZombiPerception", 0, 0, &changePerception},
    {"Exec_WakeUpSleeper", 0, 0, &wakeUpSleeper},
    {"Exec_PlayAnimation", 0, 0, &playAnimation},
    {"Exec_Screamer_ForceScream", 0, 0, &forceScream},
};
}  // namespace

void AI_Spawner_Template::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
