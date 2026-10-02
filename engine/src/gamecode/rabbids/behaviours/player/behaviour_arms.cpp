#include "rabbids/behaviours/player/behaviour_arms.h"

#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

namespace {
constexpr i32 kMove = 38, kWait = 39, kCrouchWait = 210, kCrouchMove = 211, kAction48 = 48;
}

i32 zd_BehaviourArms::update(f32, bool abort) {
    // 0x1000E8A0
    if (abort) return kDone;
    HumanPuppetFPS* p = actor_->puppet();
    i32 a = kWait;
    if (0.05f < actor_->speed() && p && p->onGround()) a = kMove;  // vt+0x6C, vt+0xCC
    if (actor_->inCrouchArea() && actor_->isRunning(0x46)) a = a == kMove ? kCrouchMove : kCrouchWait;
    if (!p) return kRunning;
    const PuppetActions& acts = p->actions();
    const i32 cur = acts.action();
    // (48, AimToNeutre, isn't interrupted while it plays or is pending)
    if (cur == kAction48) {
        if (!acts.zd_NotPlaying(kAction48)) return kRunning;
        if (acts.pending(kAction48)) return kRunning;
    }
    if (cur == a && !acts.zd_NotPlaying(a)) return kRunning;
    play(a, true, false);  // 0x1000EBC0
    return kRunning;
}

}  // namespace rabbids
