#pragma once

#include <optional>

#include "Events/Tracks/Track.h"
#include "Math/quaternion.h"

// The tracks that key a bound object's transform: type 2 its position (0x83DD10), type 3 a
// quaternion (0x83FBB0), type 14 Euler angles (0x83F8B0). Each sets its channel and keeps the
// object's others.
namespace LyN::Events {

struct EventTrackRef;

class TransformTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
};

// The key a position or rotation cue moves toward over its duration (0x83E2F0, 0x83FF60): none when
// the cue holds its value (flag 0x10, the cinematics' camera cuts) or is off (2); the next cue unless
// that one is off; cue zero for the last cue before the terminal one. A camera order picks its next
// the same way but tests the next's flag 2 at the wrap too (0x845900, eventCameraNextKey).
std::optional<size_t> eventNextKey(const EventTrackRef& track, size_t cue);

// A quaternion key's four floats
LyN::Math::Quat quatAt(const u8* p);

}  // namespace LyN::Events
