#pragma once

#include "Events/Tracks/Track.h"

// Type 1, SCR words (0x839450): each cue's compiled words run with the track's bound object as the
// frame's object, as an .efc's do (Script/Evaluator.h), with no "me" modifier.
namespace LyN::Events {

class ScriptTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
};

}  // namespace LyN::Events
