#include "Rabbids/Behaviours/Player/behaviour_arms.h"

#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace rabbids {

namespace {
constexpr i32 kMove = 38, kWait = 39, kCrouchWait = 210, kCrouchMove = 211, kAction48 = 48;
}

i32 BehaviourArms::update(f32, bool abort) {
    // 0x1000E8A0
    if (abort) return kDone;
    HumanPuppet* p = actor_->puppet();
    i32 a = kWait;
    if (0.05f < actor_->speed() && p && p->onGround()) a = kMove;  // vt+0x6C, vt+0xCC
    if (actor_->inCrouchArea() && actor_->isRunning(0x46)) a = a == kMove ? kCrouchMove : kCrouchWait;
    if (!p) return kRunning;
    const PuppetActions& acts = p->actions();
    const i32 cur = acts.action();

    // (48, AimToNeutre, isn't interrupted while it plays or is pending)
    if (cur == kAction48) {
        if (!acts.notPlaying(kAction48)) return kRunning;
        if (acts.pending(kAction48)) return kRunning;
    }

    if (cur == a && !acts.notPlaying(a)) return kRunning;
    play(a, true, false);  // 0x1000EBC0
    return kRunning;
}

}  // namespace rabbids
