// sharedLib::TriggerExec's execs on the zombies' world: a scripted point of interest the zombies
// perceive, and the profile's friend-zombie permission (docs/gameplay/flow/scripts.md 2;
// docs/gameplay/zombies.md 5.8).

#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Managers/interest_manager.h"
#include "Rabbids/Triggers/methods.h"
#include "Rabbids/Triggers/trigger.h"
#include "Rabbids/Triggers/trigger_exec.h"

namespace sharedLib {

using namespace rabbids;

namespace exec {

namespace {
// What the trigger's parameters (class 0x4C271BA8, sharedLib::TriggerExec::ZombieInterestingPoint, 0x20
// bytes, decoded once into the trigger, FUN_1001AB00) keep: m_StimulusType +0, m_LifeTime +4, m_Radius
// +8, m_Priority +0xC, m_CanBeReUse +0x10 (read, never used), m_Source +0x14, m_Followsource +0x1C,
// m_HasBeenUsed +0x1D, which the method writes back
struct InterestingPoint {
    u32 type = 0;
    f32 life = 0;
    f32 radius = 0;
    i32 priority = 0;
    bool follow = false;
    bool used = false;
};
}  // namespace

i32 activatorAddInterestingPointForZombie(ai::Model*, const reflx::MethodParams* p) {
    // 0x1001B250 -> 0x1001E780: the trigger's struct (a cue stock, param[2] 0xA423B612, has a branch
    // here too, but no SCR rule or event cue calls this method: not mirrored); 0 without parameters,
    // and always 0 otherwise. The first run puts a stimulus on the interest manager (0x10295490:
    // at the source's position, life m_LifeTime, line-of-sight and path radii both m_Radius, priority,
    // the follow flag, the source as its emitter, no addressee) and marks the struct used; a later run
    // keeps it used while the manager still holds a stimulus of that source and type (0x10296000) and
    // clears it otherwise, so the next run adds it again. [I] The DLL reads the position of a null source
    // (OBJ_PosGet of 0): nothing is done here without one.
    const reflx::View* v = methodParams(p);
    const ai::Trigger* trigger = ai::Trigger::from(p);
    if (!v || !trigger) return 0;
    InterestingPoint& kept = trigger->state<InterestingPoint>([v] {
        InterestingPoint s;
        s.type = u32(v->i32Field("m_StimulusType").value_or(0));
        s.life = v->f32Field("m_LifeTime").value_or(0.0f);
        s.radius = v->f32Field("m_Radius").value_or(0.0f);
        s.priority = v->i32Field("m_Priority").value_or(0);
        s.follow = v->boolField("m_Followsource").value_or(false);
        s.used = v->boolField("m_HasBeenUsed").value_or(false);

        return s;
    });

    InterestingPoint point = kept;
    OBJ* source = paramObject(*v, "m_Source");
    InterestManager* interest = InterestManager::instance();

    if (!source || !interest) return 0;

    if (!point.used) {
        core::Vec3 position;
        g_AIFunctionTable->OBJ_PosGet(source, &position);
        interest->emit(position, point.life, point.radius, point.radius, point.priority, point.follow, source,
                       point.type, nullptr);
        point.used = true;
    } else if (!interest->exists(source, point.type)) {
        point.used = false;
    }

    kept.used = point.used;
    return 0;
}

i32 allowFriendZombies(ai::Model*, const reflx::MethodParams*) {
    // 0x1001B490 -> 0x1001F490: the game object's save manager (+0xA4) gets its profile's
    // allowFriendZombies set (0x101BB520); 1
    if (Universe* universe = Universe::instance()) universe->saves().allowFriendZombiesSet();
    return 1;
}

}  // namespace exec

}  // namespace sharedLib
