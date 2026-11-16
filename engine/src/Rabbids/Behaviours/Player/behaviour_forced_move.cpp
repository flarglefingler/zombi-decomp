#include "Rabbids/Behaviours/Player/behaviour_forced_move.h"

#include "Rabbids/Player/PlayableActor/playable_actor.h"

namespace rabbids {

i32 BehaviourForcedMove::update(f32, bool abort) {
    // 0x10100E90: even an interrupted update submits and consumes this
    // frame's command before returning its status.
    actor_->forcedMoveApply();
    return abort ? kAborted : kRunning;
}

}  // namespace rabbids
