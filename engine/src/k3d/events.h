#pragma once

#include <optional>

#include "core/math.h"
#include "res/resource.h"

// Object event tracks: an object's .eve component (role 13) points at a track list (.tre, tag
// TRE_, loaded by 0x70C200 up to version 0x24). A track holds timed events; a type-1 track's
// events (0x790E40, 0x839340) each run a small compiled AI script when the track reaches them
// (0x791060, from the per-object update 0x770770). The engine only understands the one shape
// the shipped data uses to spin lights: a looping type-1 track whose events each call
// OBJ_RotateLocal (AI function token 0x1BBCFFFF, 0x6D1670 -> 0x6D1A00) on the object with a
// constant vector.
namespace k3d {

struct EventSpin {
    core::Vec3 step;  // radians about the local X, Y and Z axes per loop, applied in that order
    f32 period = 0;   // seconds per loop: the events' frame delays x the list's m_FrameDelay
};

// The spin a track list describes, or nothing when it does anything else. Throws core::LoadError
// on a malformed list.
std::optional<EventSpin> parseEventSpin(const res::Resource& trackList);

}  // namespace k3d
