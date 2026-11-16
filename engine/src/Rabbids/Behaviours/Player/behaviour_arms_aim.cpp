#include "Rabbids/Behaviours/Player/behaviour_arms_aim.h"

#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace rabbids {

namespace {
constexpr i32 kIronSightWait = 42, kIronSightMove = 43;

// The actions it doesn't cut while they play or are pending: 47 NeutreToAim, 62 RushToAim, 93
// ReloadToAim, 94, 51 TakeOutToAim, 40 IronSight_Shoot (not 41, IronSight_ShootBlank:
// docs/known-bugs.md #70)
bool kept(i32 a) { return a == 0x2F || a == 0x3E || a == 0x5D || a == 0x5E || a == 0x33 || a == 0x28; }
}  // namespace

i32 BehaviourArmsAim::update(f32, bool abort) {
    // 0x1000E7D0
    if (abort) return kAborted;
    HumanPuppet* p = actor_->puppet();
    const i32 a = 0.05f < actor_->speed() && p && p->onGround() ? kIronSightMove : kIronSightWait;  // vt+0x6C, vt+0xCC
    if (!p) return kRunning;
    const PuppetActions& acts = p->actions();
    const i32 cur = acts.action();  // +0xE8

    // 0x1025BE80 (it has played) / 0x1025BEC0 (pending)
    if ((!acts.notPlaying(cur) || acts.pending(cur)) && kept(cur)) return kRunning;
    if (cur == a && !acts.notPlaying(a)) return kRunning;
    play(a, true, false);  // 0x1000EBC0

    return kRunning;
}

}  // namespace rabbids
