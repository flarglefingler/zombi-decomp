#include "Events/Tracks/Track.h"

#include "Events/TrackList.h"
#include "Events/Tracks/action.h"
#include "Events/Tracks/TracksAnimation.h"
#include "Events/Tracks/CameraOrder.h"
#include "Events/Tracks/CinematicTrack.h"
#include "Events/Tracks/parameter.h"
#include "Events/Tracks/script.h"
#include "Events/Tracks/Snapshot.h"
#include "Events/Tracks/sound.h"
#include "Events/Tracks/Transform.h"
#include "Events/Tracks/trigger.h"
#include "Events/Tracks/video.h"

namespace LyN::Events {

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

}  // namespace LyN::Events
