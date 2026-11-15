#include "rabbids/behaviours/bunny/behaviour_delayed_action.h"

namespace rabbids {

void zd_BehaviourDelayedAction::configure(i32 action, f32 delay) {
    // 0x10091DE0
    action_ = action;
    delay_ = delay;
    started_ = delay == 0.0f;
}

void zd_BehaviourDelayedAction::enter(bool resumed) {
    // 0x10091710
    const i32 kept = action_;
    if (!started_) action_ = -1;
    zd_BehaviourPlayAction::enter(resumed);
    action_ = kept;
}

i32 zd_BehaviourDelayedAction::update(f32 dt, bool abort) {
    // 0x10091C10
    f32 t = delay_ - dt;
    if (0.0f <= -t) t = 0.0f;
    delay_ = t;
    if (abort) return kAborted;
    if (!started_) {
        if (t == 0.0f) {
            actionPlay(action_, false, false);  // 0x1000EBC0
            started_ = true;
        }

        return kRunning;
    }

    return zd_BehaviourPlayAction::update(dt, false);  // 0x1000E770
}

}  // namespace rabbids
