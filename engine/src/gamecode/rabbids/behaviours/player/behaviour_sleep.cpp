#include "rabbids/behaviours/player/behaviour_sleep.h"

#include "rabbids/flow/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/gpe/interactive_bed.h"
#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

i32 zd_BehaviourSleep::update(f32 dt, bool abort) {
    // 0x101030C0: after m_SleepTime, do the one-shot, then wait while saving is busy.
    time_ += dt;
    if (!bed_ || !actor_) return abort ? kAborted : kFailed;
    if (abort && time_ < actor_->sleepTime()) return kAborted;
    Universe* u = Universe::instance();
    if (!u) return kFailed;
    if (!saved_ && time_ >= actor_->sleepTime()) {
        saved_ = true;
        u->saves().sleepComplete(*actor_, bed_->resumeWog());
    }
    if (saved_ && !u->saves().busy() && bed_->cineReady()) return kDone;
    return kRunning;
}

}  // namespace rabbids
