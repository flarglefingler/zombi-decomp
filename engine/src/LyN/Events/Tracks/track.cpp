#include "Events/Tracks/track.h"

#include "Events/track_list.h"
#include "Events/Tracks/action.h"
#include "Events/Tracks/animation.h"
#include "Events/Tracks/camera_order.h"
#include "Events/Tracks/cina.h"
#include "Events/Tracks/parameter.h"
#include "Events/Tracks/script.h"
#include "Events/Tracks/snapshot.h"
#include "Events/Tracks/sound.h"
#include "Events/Tracks/transform.h"
#include "Events/Tracks/trigger.h"
#include "Events/Tracks/video.h"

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
