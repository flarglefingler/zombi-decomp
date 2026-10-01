#include "rabbids/behaviour_arms.h"

#include "rabbids/human_puppet_fps.h"
#include "rabbids/playable_actor.h"

namespace rabbids {

namespace {
constexpr i32 kMove = 38, kWait = 39, kCrouchWait = 210, kCrouchMove = 211, kAction48 = 48;
}

void zd_BehaviourArms::play(i32 action, bool b1, bool b2) {
    // 0x1000EBC0
    action_ = action;
    b1_ = b1;
    b2_ = b2;
    if (action == -1) return;
    HumanPuppetFPS* p = actor_->puppet();
    if (!p) return;
    p->playAction(action, b1, b2, 0);  // 0x1025BF60
    kitAction_ = p->actions().kitAction();
}

void zd_BehaviourArms::enter(bool) {
    // 0x1000E600: an action asked for before (a resumed one's, through its serialize) asked for
    // again after the current one is stopped; a fresh one (the player's) has none
    HumanPuppetFPS* p = actor_->puppet();
    if (!p) return;
    if (action_ == -1) {
        if (generic_ != -1) {
            p->stopAction(p->actions().action());  // 0x1025BFC0
            p->playGenericAction(generic_, b1_, b2_, 0);  // 0x1000EC20
        }
    } else {
        p->stopAction(p->actions().action());
        play(action_, b1_, b2_);
    }
    // (+0x14, a sound played again through the puppet, 0x10274E90: −1 for the player's)
    (void)sound_;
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
    // (48, not the player's, isn't interrupted while it plays or is pending)
    if (cur == kAction48) {
        if (!acts.zd_NotPlaying(kAction48)) return kRunning;
        if (acts.pending(kAction48)) return kRunning;
    }
    if (cur == a && !acts.zd_NotPlaying(a)) return kRunning;
    play(a, true, false);
    return kRunning;
}

void zd_BehaviourArms::exit(bool) {
    // 0x1000E720: its action stopped (the puppet's StopAction: only when it's still the wanted
    // one), unless asked with b2
    if (b2_) return;
    HumanPuppetFPS* p = actor_->puppet();
    if (!p) return;
    if (action_ != -1) p->stopAction(action_);  // vt+0x12C
}

}  // namespace rabbids
