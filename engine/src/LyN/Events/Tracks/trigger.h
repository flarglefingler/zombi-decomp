#pragma once

#include "Events/Tracks/Track.h"

// Type 22, a trigger (0x83B340 -> 0x700CD0: the cue's reflected ai::Trigger stock run), and type
// 21, a dialogue (0x841960: the metadata's optional trigger, after 0x463890 delivers the cue's OLI
// line). Both stocks use 0x7AC550's KUHC framing; the DLL registered the ai::Trigger executor with
// the class registry at its start.
namespace LyN::Events {

class TriggerTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
};

}  // namespace LyN::Events
