#include "rabbids/player/playable_actor/playable_actor.h"

#include <algorithm>

#include "rabbids/camera/cam_playable_actor_camera.h"
#include "rabbids/interfaces.h"

namespace rabbids {

void PlayableActor::shakeAdd(i32 action, i32 channel, f32 duration, bool unique) {
    // 0x100E31B0: duplicate channels refused; -2 takes item 0's action duration.
    if (unique)
        for (const Shake& s : shakes_)
            if (s.channel == channel) return;
    if (duration == -2.0f) duration = camera_ ? camera_->shakeDuration(action) : 0.0f;
    shakes_.insert(shakes_.begin(), {action, channel, g_AIFunctionTable->TIME_Get(), duration});
}

void PlayableActor::shakeUpdate() {
    // 0x100E34D0: expire before choosing the first entry; -1 is indefinite.
    std::erase_if(shakes_, [](const Shake& s) {
        return s.duration != -1.0f && g_AIFunctionTable->TIME_Elapsed(s.start, s.duration);
    });
    if (camera_) camera_->shakeAction(shakes_.empty() ? 0 : shakes_.front().action);
}

}  // namespace rabbids
