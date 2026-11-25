#pragma once

#include "BigFile/Archive.h"

// ParticleCensus (header): zd_dump --census-particles, how the shipped .pam and .par files use the emitter fields the
// engine models one at a time (the speed types, the orientations, the PARFlags bits, the render types, the shapes and
// the classes of the materials their phases use). It reads the data only and changes nothing; docs/formats/vfx.md, the
// marker sweep's items M010 to M012.

namespace Host::Tools {

// Prints one line per value of each field with the number of emitters (and of `.par` elements) that hold it and the
// first few names. Returns 0.
int particleCensus(const LyN::BigFile::Library& library);

}  // namespace Host::Tools
