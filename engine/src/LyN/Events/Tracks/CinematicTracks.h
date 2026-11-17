#pragma once

#include <memory>
#include <optional>

#include "Events/Tracks/Track.h"
#include "Math/quaternion.h"

// The tracks of a cinematic that move an object or a camera, and the helpers they share:
//   CameraOrderTrack  type 12, a camera order: the bound camera's transform and focal
//   CinaTrack         type 23, a nested CINA list played by a child event runner on the bound object
//   TransformTrack    types 2, 3 and 14, the bound object's position, quaternion or Euler angles
//   eventNextKey, eventCameraNextKey  the key a cue moves toward (position/rotation and camera orders)
// Was: CameraOrder.h / CameraOrder.cpp (CameraOrderTrack, cameraOrderApply, eventCameraNextKey), CinematicTrack.h /
// CinematicTrack.cpp (CinaTrack) and Transform.h / Transform.cpp (TransformTrack, eventNextKey, quatAt), all folded
// into this file in wave 5 (docs/after-finishing/target-structure.csv). Specs: docs/formats/video.md,
// docs/formats/animation.md.

// Type 12, a camera order (0x8458A0 selects 0x845900 for the shipped type-1 orders): the bound
// camera's transform and focal. A nested CINA's camera tracks use the same serializer (cina.h).
namespace LyN::Events {

class CameraOrderTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
};

}  // namespace LyN::Events

namespace LyN::Objects {
class GameObject;
}

namespace LyN::Resource {
class Resource;
}

namespace LyN::Events {

struct EventTrackRef;

// 0x845900 on `target`: the order of cue `cue` toward the next, `fraction` of the way
void cameraOrderApply(const LyN::Resource::Resource& file, const EventTrackRef& track, size_t cue, f32 fraction,
                      LyN::Objects::GameObject& target);

// The order a camera cue moves toward (0x845900): index + 1 before the last active cue, else 0;
// none when this cue holds (0x10) or that one is off (2)
std::optional<size_t> eventCameraNextKey(const EventTrackRef& track, size_t cue);

// Type 23, a nested CINA (0x83AF50): the cue's CINA list bound to a child event runner, seeked to
// its start frame and advanced at the cue's rate; its position, quaternion and scale tracks (2, 3,
// 4) compose the bound object's transform, its camera orders (12) move the bound camera.
class CinaTrack final : public EventTrack {
public:
    CinaTrack();
    ~CinaTrack() override;
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
    void stop(EventModifier& event) override;

private:
    struct Nested;
    void applyChild(Nested& nested, LyN::Objects::GameObject& target, size_t track, size_t cue, f32 fraction);

    std::unique_ptr<Nested> nested_;
};

// The tracks that key a bound object's transform: type 2 its position (0x83DD10), type 3 a
// quaternion (0x83FBB0), type 14 Euler angles (0x83F8B0). Each sets its channel and keeps the
// object's others.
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
LyN::Math::Quat quatAt(const u8* key);

}  // namespace LyN::Events
