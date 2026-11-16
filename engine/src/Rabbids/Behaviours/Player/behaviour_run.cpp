#include "Rabbids/Behaviours/Player/behaviour_run.h"

#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace rabbids {

namespace {
constexpr i32 kRushBegin = 0x2002E, kRushCycle = 0x2002F;

void rushEnded(void* context, i32, i32 reason) {
    // 0x100FA880: the rush's begin ended by itself (reason 0): its cycle
    if (reason != 0) return;
    if (HumanPuppet* p = static_cast<PlayableActor*>(context)->puppet())
        p->playGenericAction(kRushCycle, true, false, 0);
}
}  // namespace

void BehaviourRun::enter(bool) {
    // 0x100F7FD0: the running gait (0x100E0780), the rush's begin (0x1025BF90: the generic action
    // 0x2002E, b1), its end callback (0x1025BC10; the action from the map, 0x1025BCF0) on the actor
    PlayableActor& a = *actor_;
    a.setGait(1);
    HumanPuppet* p = a.puppet();
    if (!p) return;
    p->playGenericAction(kRushBegin, true, false, 0);
    (void)p->genericLookup(kRushBegin);  // the end callback's action (0x1025BCF0; only the no-puppet path uses it)
    p->actions().endCallbackSet(&a, &rushEnded);
}

i32 BehaviourRun::update(f32 dt, bool abort) {
    // 0x101027A0
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();
    if (!p || p->gait() != 1) return kFailed;  // (vt+0x90 -> vt+0x1A4)
    if (a.staminaLow()) return kDone;          // +0xC30
    a.runCommand();                            // 0x100F6020
    a.updateStamina(0, dt);                    // 0x100E0870

    return abort ? kAborted : kRunning;
}

void BehaviourRun::exit(bool) {
    // 0x100F9F30: the walking gait back when it was running; the rush's end callback forgotten
    // while its begin is the generic action asked for (0x1025BCA0)
    PlayableActor& a = *actor_;
    HumanPuppet* p = a.puppet();
    if (!p) return;
    if (p->gait() == 1) a.setGait(0);
    if (p->actions().generic() == kRushBegin) p->actions().endCallbackClear();
}

}  // namespace rabbids
