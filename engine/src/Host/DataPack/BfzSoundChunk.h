#pragma once

#include <span>
#include <vector>

#include "DataPack/SoundCodecs.h"
#include "Gear/Types.h"

// The chunk codec of the compact profile's sound archives (BfzType::FlacSound, data-optimiser.md 13.4): the chunk's
// unpacked bytes cut into segments, the PCM of a wave as FLAC and everything else (the waves' headers, a PCM edge that
// is not a whole sample frame) as it is. A chunk decodes on its own: it needs neither the files around it nor the
// archive's tables, so a ranged read of a streamed wave decodes one chunk as it does from an LZO archive.
//   chunk     u32 segment count, then the segments in order
//   segment   u8 codec (0 stored, 1 FLAC), 3 bytes 0, u32 unpacked size, u32 stored size, the stored bytes
// A FLAC segment is kept only when it is smaller than the bytes it replaces.
// Ours.

namespace Host::DataPack {

// A wave's PCM in the archive's unpacked address space
struct PcmRange {
    u64 offset = 0;
    u64 size = 0;
    PcmFormat format;
};

// `ranges` sorted by offset; those outside the chunk are ignored. Throws Gear::LoadError.
std::vector<u8> soundChunkCompress(std::span<const u8> chunk, u64 unpackedOffset, std::span<const PcmRange> ranges);

// Exactly `size` bytes. Throws Gear::LoadError on a malformed chunk.
std::vector<u8> soundChunkDecompress(std::span<const u8> chunk, size_t size);

}  // namespace Host::DataPack
