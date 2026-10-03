#include "rabbids/behaviours/player/behaviour_refire.h"

#include "rabbids/player/human_puppet_fps.h"
#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

void zd_BehaviourRefire::enter(bool resumed) {
    // 0x1025E4A0: the actor's playable (vt+0x12C), its 0x100E19E0
    (void)resumed;
    if (actor_) actor_->refireStart();
}

i32 zd_BehaviourRefire::update(f32 dt, bool abort) {
    // 0x1025E8A0: not aborted and the weapon not ready to chain (the actor's vt+0x1F8): done once
    // the arms' attack action (0x100E5C30(0)) isn't playing (0x1025BE80), else running; otherwise 3
    (void)dt;
    PlayableActor* pa = actor_;
    if (!abort && pa && !pa->chainReady()) {
        const i32 a = pa->attackAction();
        const HumanPuppetFPS* p = pa->puppet();
        return !p || p->actions().zd_NotPlaying(a) ? kDone : kRunning;
    }
    return kAborted;
}

}  // namespace rabbids
