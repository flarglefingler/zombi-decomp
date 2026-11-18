#pragma once

#include <filesystem>
#include <functional>
#include <span>
#include <string>
#include <vector>

#include "DataPack/BfzFormat.h"

// Writing one .bfz archive in the retail layout (BfzFormat.h): the files' bytes back to back in the unpacked address
// space ("slots": one per stored content, which several keys may share), cut into 512 KiB chunks, each chunk encoded by
// the archive's codec on worker threads, and the tables written as the retail archives have them. The file is written
// under a temporary name and renamed when complete.
// Ours.

namespace Host::DataPack {

struct BfzEntryRow {
    u32 key = 0;
    std::string name;  // at most 0x3F bytes are kept
    u32 slot = 0;
};

// Encodes one chunk's unpacked bytes (its offset in the unpacked address space given) for the archive's type.
using BfzChunkEncoder = std::function<std::vector<u8>(std::span<const u8> chunk, u64 unpackedOffset)>;

struct BfzWriteResult {
    u64 fileBytes = 0;
    u64 unpackedBytes = 0;
    u32 chunks = 0;
    u64 dataStart = 0;  // where the first slot begins, in both address spaces
};

// The unpacked offset of each slot when the tables hold `entryCount` files and `chunkCount` chunks: the table end, then
// the slots back to back.
u64 bfzDataStart(size_t entryCount, u32 chunkCount);

// `data` holds the slots back to back, `slotSizes` their sizes. Throws Gear::LoadError.
BfzWriteResult writeBfz(const std::filesystem::path& path, BfzType type, std::span<const u64> slotSizes,
                        std::span<const BfzEntryRow> entries, std::span<const u8> data, const BfzChunkEncoder& encoder,
                        unsigned threads);

// The encoder of a stored, LZO or LZMA archive (the sound type's needs the waves: BfzSoundChunk.h)
BfzChunkEncoder bfzEncoderFor(BfzType type);

}  // namespace Host::DataPack
