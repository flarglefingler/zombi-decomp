#pragma once

#include <optional>

#include "Events/Tracks/Track.h"

namespace LyN::Objects {
class GameObject;
}
namespace LyN::Resource {
class Resource;
}

// Type 12, a camera order (0x8458A0 selects 0x845900 for the shipped type-1 orders): the bound
// camera's transform and focal. A nested CINA's camera tracks use the same serializer (cina.h).
namespace LyN::Events {

struct EventTrackRef;

class CameraOrderTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
};

// 0x845900 on `target`: the order of cue `cue` toward the next, `fraction` of the way
void cameraOrderApply(const LyN::Resource::Resource& file, const EventTrackRef& track, size_t cue, f32 fraction,
                      LyN::Objects::GameObject& target);

// The order a camera cue moves toward (0x845900): index + 1 before the last active cue, else 0;
// none when this cue holds (0x10) or that one is off (2)
std::optional<size_t> eventCameraNextKey(const EventTrackRef& track, size_t cue);

}  // namespace LyN::Events
