#pragma once

#include "BigFile/Archive.h"

namespace Host::Tools {

// zd_dump --check-edge-weights: the per-joint weights of the two take-in animations that carry them
// (docs/formats/census.md 3), through the animation job (0xC34750, 0xC35410, 0xC2E3A0)
int edgeWeightsCheck(const LyN::BigFile::Library& lib);

}  // namespace Host::Tools
