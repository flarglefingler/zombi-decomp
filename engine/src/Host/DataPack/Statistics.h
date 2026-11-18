#pragma once

#include <map>
#include <set>
#include <string>
#include <vector>

#include "DataPack/PackIndex.h"
#include "DataPack/SourceScan.h"
#include "DataPack/TexturePolicy.h"

// The numbers of data-optimiser.md 3 and 6, from a scan: duplication (copies, keys, contents), bytes by kind (all
// copies and unique), textures by format, by size and by mip level, the classes with their counts and bytes, and what
// each held-back setting leaves resident. Text, one table after another. And the list of cut-out textures to check on
// screen.
// Ours.

namespace Host::DataPack {

std::string scanStatistics(const SourceScan& scan, const std::vector<TextureDecision>& decisions);

// The cut-out textures: every texture a material layer with the alpha-test flag (USE_ALPHATEST) uses as its diffuse,
// one line each (format, size, class, the materials that use it), DXT1 first (BC1's one-bit alpha is what ASTC
// re-encodes least exactly; data-optimiser.md 7.2). For checking the mobile target on screen.
std::string cutoutReport(const SourceScan& scan, const std::vector<TextureDecision>& decisions);

// A pack's stored bytes from its index: by content kind and by tier, with the original bytes they stand for, the
// texture classes' bytes, and the segment files.
std::string packSummary(const PackIndex& index);

// Those textures' contents, each with the names of the materials that alpha-test it
std::map<u32, std::set<std::string>> cutoutTextures(const SourceScan& scan);

}  // namespace Host::DataPack
