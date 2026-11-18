#pragma once

#include <span>
#include <vector>

#include "Gear/Types.h"

// The .bfz chunk of an LZMA archive (type 8), as the exe reads it (FUN_00C18D20 case 8 -> FUN_00C2EC00, the LZMA SDK's
// LzmaDecode): the 5 LZMA property bytes (lc/lp/pb, then the dictionary size), then the raw LZMA stream, which the exe
// decodes until the chunk's unpacked size is out. The stream is written without an end marker. Encoding and decoding
// go through liblzma (xz, LZMA1 with a known size).
// Ours (the codec is the exe's; the writer and the reader are ours).

namespace Host::DataPack {

constexpr size_t kLzmaPropertyBytes = 5;

// `preset` is xz's 0 to 9. Throws Gear::LoadError.
std::vector<u8> lzmaChunkCompress(std::span<const u8> input, u32 preset = 6);

// Exactly `size` bytes. Throws Gear::LoadError on a malformed chunk.
std::vector<u8> lzmaChunkDecompress(std::span<const u8> chunk, size_t size);

}  // namespace Host::DataPack
