#pragma once

#include "eve/tracks/track.h"

// Type 10, a sound (0x839CD0): each cue's resource handed to SLib with its type, at the bound
// object when that isn't the event's own; stopped when the resource changes or the track stops
// (vt+0x54, 0x83A030).
namespace eve {

class SoundTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
    void stop(EventModifier& event) override;

private:
    u32 instance_ = 0;
};

}  // namespace eve
