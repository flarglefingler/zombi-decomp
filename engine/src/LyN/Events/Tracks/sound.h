#pragma once

#include "Events/Tracks/Track.h"

// Type 10, a sound (0x839CD0): each cue's resource handed to SLib with its type, at the bound
// object when that isn't the event's own; stopped when the resource changes or the track stops
// (vt+0x54, 0x83A030). The track keeps one slot (the state's +0x18: the instance and the cue it was
// started for), so a cue's sound starts once however often the cue is applied, and a finished sound is
// not started again.
//
// The sound clock (SA-020): while the sound plays and the frame time isn't zero, the track's cue time
// is the instance's playback position (slib::ai vt+0x7C), not what dt added to it, so the track, and
// through EventTransport::update every other track of the event, runs at the pace the audio is played.
// A sound that has not started yet (its wave still loading, a delay) holds the event at its start; a
// paused one holds it where it is; one that has ended lets the track carry on by dt.
namespace LyN::Events {

class SoundTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
    void stop(EventModifier& event) override;

private:
    u32 instance_ = 0;    // the slot's instance (+0)
    size_t slotCue_ = 0;  // the slot's cue (+4): the cue index plus one, 0 for none
};

}  // namespace LyN::Events
