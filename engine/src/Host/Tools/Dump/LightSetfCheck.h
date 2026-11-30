#pragma once

#include "BigFile/Archive.h"

// LightSetfCheck (header): zd_dump's check of MDF_Setf and MDF_Getf on the light modifier (K3D/LightModifier.h).
// Was: nothing (new).

namespace Host::Tools {

// Part of zd_dump --check-lights: for the first shipped light of each type that has parameters, MDF_Setf with the
// keys the exe's switch takes for the type (0x7E8750), each through the clamp of its own command (the render item's
// executor 0x508230: the radii keep their order, a spot's angles theirs, a twist stays in 0..0.95, a sun's shadow
// distance in 10..1000 and its cascade factor in 0.2..0.5), MDF_Getf reading the type data back (0x7E7730), a box
// direction light's keys 202 to 204 being its shaft modulators and the keys of another type changing nothing. Prints
// "ok" / "FAIL" lines; returns the number of failures.
int lightSetfCheck(const LyN::BigFile::Library& library);

}  // namespace Host::Tools
