#pragma once

#include <string>
#include <vector>

#include "DataPack/SourceScan.h"
#include "DataPack/TexturePolicy.h"

// The numbers of data-optimiser.md 3 and 6, from a scan: duplication (copies, keys, contents), bytes by kind (all
// copies and unique), textures by format, by size and by mip level, the classes with their counts and bytes, and what
// each held-back setting leaves resident. Text, one table after another.
// Ours.

namespace Host::DataPack {

std::string scanStatistics(const SourceScan& scan, const std::vector<TextureDecision>& decisions);

}  // namespace Host::DataPack
