#include "Rabbids/Behaviours/Player/behaviour_refire.h"

#include "Rabbids/Player/HumanPuppetFPS/human_puppet_fps.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace rabbids {

void BehaviourRefire::enter(bool resumed) {
    // 0x1025E4A0: the actor's playable (vt+0x12C), its 0x100E19E0
    (void)resumed;
    if (actor_) actor_->refireStart();
}

i32 BehaviourRefire::update(f32 dt, bool abort) {
    // 0x1025E8A0: not aborted and the weapon not ready to chain (the actor's vt+0x1F8): done once
    // the arms' attack action (0x100E5C30(0)) isn't playing (0x1025BE80), else running; otherwise 3
    (void)dt;
    PlayableActor* pa = actor_;
    if (!abort && pa && !pa->chainReady()) {
        const i32 a = pa->attackAction();
        const HumanPuppet* p = pa->puppet();
        return !p || p->actions().notPlaying(a) ? kDone : kRunning;
    }

    return kAborted;
}

}  // namespace rabbids
