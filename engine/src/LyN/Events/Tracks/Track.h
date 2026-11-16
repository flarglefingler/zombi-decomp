#pragma once

#include <memory>

#include "Gear/Core/Types.h"

namespace LyN::Bink {
struct Frame;
}

// An event's tracks: one object per track of its list, of the class its type names (the factory
// 0x791590), each applying the cue the transport reaches (vt+0x38) and cleaning up when the track
// stops (vt+0x54). The types: 1 SCR words (script.h), 2 / 3 / 14 a position, a quaternion or Euler
// angles (transform.h), 7 / 8 / 9 a parameter of a modifier (parameter.h), 10 a sound (sound.h),
// 11 a comment (nothing: 0x61DAC0), 12 a camera order (camera_order.h), 17 an animation with its
// signals (animation.h), 20 a snapshot (snapshot.h), 21 / 22 a dialogue or a trigger (trigger.h),
// 23 a nested CINA (cina.h), 24 a Bink video (video.h). Any other type the list's parser reads does nothing here.
namespace LyN::Events {

class EventModifier;
struct EventTrackRef;

class EventTrack {
public:
    virtual ~EventTrack() = default;

    // vt+0x38: the cue `cue` of track `track` reached `fraction` of its duration
    virtual void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
        (void)event;
        (void)track;
        (void)cue;
        (void)fraction;
    }

    // vt+0x54: the track stopped (the transport's 0x83C8E0)
    virtual void stop(EventModifier& event) { (void)event; }

    // A video track's current frame for the renderer, none for the other types
    virtual const LyN::Bink::Frame* videoFrame() const { return nullptr; }
};

// 0x791590: a track of the type its reference names
std::unique_ptr<EventTrack> makeEventTrack(const EventTrackRef& ref);

}  // namespace LyN::Events
