#include "eve/tracks/track.h"

#include "eve/track_list.h"
#include "eve/tracks/action.h"
#include "eve/tracks/animation.h"
#include "eve/tracks/camera_order.h"
#include "eve/tracks/cina.h"
#include "eve/tracks/parameter.h"
#include "eve/tracks/script.h"
#include "eve/tracks/snapshot.h"
#include "eve/tracks/sound.h"
#include "eve/tracks/transform.h"
#include "eve/tracks/trigger.h"
#include "eve/tracks/video.h"

namespace eve {

std::unique_ptr<EventTrack> makeEventTrack(const EventTrackRef& ref) {
    switch (ref.type) {
        case 1:
            return std::make_unique<ScriptTrack>();
        case 2:
        case 3:
        case 14:
            return std::make_unique<TransformTrack>();
        case 7:
        case 8:
        case 9:
            return std::make_unique<ParameterTrack>();
        case 10:
            return std::make_unique<SoundTrack>();
        case 12:
            return std::make_unique<CameraOrderTrack>();
        case 13:
            return std::make_unique<ActionTrack>();
        case 17:
            return std::make_unique<AnimationTrack>();
        case 20:
            return std::make_unique<SnapshotTrack>();
        case 21:
        case 22:
            return std::make_unique<TriggerTrack>();
        case 23:
            return std::make_unique<CinaTrack>();
        case 24:
            return std::make_unique<VideoTrack>();
        default:
            return std::make_unique<EventTrack>();  // 11: a comment (0x61DAC0, empty)
    }
}

}  // namespace eve
