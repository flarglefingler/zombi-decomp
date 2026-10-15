#pragma once

#include "eve/tracks/track.h"

// Types 7, 8 and 9, a parameter (0x83C3F0, cues 0x83C140): a float, a colour or a vector a cue
// gives, held (cue flag 0x10), interpolated toward the next cue's (linear, or with flag 0x20 the
// cubic Bézier through the cue's two control points, 0x6FE890) and set on a modifier of the bound
// object (the track's u32_Modifier: bit 0 there is one, its class in bits 17 and up, its rank in
// bits 1-15; the object's modifier of that class and rank, 0x6FE970 -> 0x6339A0) through its
// vt+0x80 MDF_Setf (u32_Param1 the parameter). The Safe House's generator events set the room's
// render-parameter volume's precomputed-light groups this way. [I] Only the float (type 7) is set:
// the colour's (vt+0x7C) and the vector's (vt+0x84) aren't mirrored, nor a modifier found by ID or
// a world's (the track flags 0x20 / 0x40), nor cue flag 0x100's curve over the fraction (a fixed
// curve from (0, 0) to (1, 1)) (docs/deviations.md T170).
namespace eve {

class ParameterTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
};

}  // namespace eve
