#pragma once

#include "Events/Tracks/Track.h"

namespace LyN::Events {

// Type 13 selects an action on the bound ACT component (0x83CB70).
class ActionTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
};

}  // namespace LyN::Events
