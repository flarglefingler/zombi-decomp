#pragma once

#include <span>
#include <vector>

#include "Gear/Types.h"

// One zstd frame per stored piece (data-optimiser.md 5.3): compress at a level, decompress to a known size.
// Ours: the retail archives use LZO (LyN/BigFile/Lzo.h).

namespace Host::DataPack {

constexpr size_t kZstdPartBytes = 512 * 1024;  // the largest piece of a geometry or other file (a retail chunk's size)

std::vector<u8> zstdCompress(std::span<const u8> bytes, int level);
std::vector<u8> zstdDecompress(std::span<const u8> frame, size_t originalSize);  // throws Gear::LoadError

}  // namespace Host::DataPack
