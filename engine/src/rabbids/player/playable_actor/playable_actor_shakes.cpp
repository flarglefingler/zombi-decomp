#include "rabbids/player/playable_actor/playable_actor.h"

#include <algorithm>
#include <cmath>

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

#pragma clang fp contract(off)
void PlayableActor::grabNearlyShake(core::Vec3 zombiePosition) {
    // 0x100AAD90: from the player to the zombie, normalised; against the player's sight (vt+0x2C)
    // >= 0.7 is in front (1), <= -0.7 behind (2), else against its right (vt+0x24) <= 0 is the
    // left (4), the right (3); queued with -2 (the action's length) on channel 1 (0x100E31B0)
    const core::Vec3 at = object->zd_PosGet();
    const f32 dx = zombiePosition.x - at.x;
    const f32 dy = zombiePosition.y - at.y;
    const f32 dz = zombiePosition.z - at.z;
    const f32 inverse = 1.0f / std::sqrt(dy * dy + dx * dx + dz * dz);
    const core::Vec3 sight = object->zd_SightGet();
    const f32 front = sight.y * inverse * dy + sight.x * inverse * dx + sight.z * inverse * dz;
    i32 action;

    if (-0.7f < front) {
        if (front < 0.7f) {
            const core::Vec3 right = object->zd_XAxisGet();
            const f32 side = right.y * inverse * dy + right.x * inverse * dx + right.z * inverse * dz;
            action = (side <= 0.0f ? 1 : 0) + 3;
        } else {
            action = 1;
        }
    } else {
        action = 2;
    }

    shakeAdd(action, 1, -2.0f, false);
}
#pragma clang fp contract(on)

void PlayableActor::shakeUpdate() {
    // 0x100E34D0: expire before choosing the first entry; -1 is indefinite.
    std::erase_if(shakes_, [](const Shake& s) {
        return s.duration != -1.0f && g_AIFunctionTable->TIME_Elapsed(s.start, s.duration);
    });

    if (camera_) camera_->shakeAction(shakes_.empty() ? 0 : shakes_.front().action);
}

}  // namespace rabbids
