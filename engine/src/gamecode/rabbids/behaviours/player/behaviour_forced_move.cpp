#include "rabbids/behaviours/player/behaviour_forced_move.h"

#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

i32 zd_BehaviourForcedMove::update(f32, bool abort) {
    // 0x10100E90: even an interrupted update submits and consumes this
    // frame's command before returning its status.
    actor_->zd_ForcedMoveApply();
    return abort ? kAborted : kRunning;
}

}  // namespace rabbids
