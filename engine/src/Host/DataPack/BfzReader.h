#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "DataPack/BfzFormat.h"

// Reading a .bfz archive of any codec type (BfzFormat.h): the tables as LyN::BigFile::Archive reads them (the chained
// chunk table blocks, the rows up to the chunk count), and each chunk decoded by the archive's type: stored, NOT, LZO
// (LyN::BigFile::lzo1xDecompress), LZMA (LzmaChunk.h) or the sound chunks (BfzSoundChunk.h). The engine's reader decodes
// LZO only; this one is the tool's, for the compact profile and for verify. With `checkChecksums` each chunk's XXH64
// must be the row's checksum (the writer's; retail archives carry other values).
// Ours.

namespace Host::DataPack {

struct BfzReadEntry {
    u32 key = 0;
    std::string name;
    u64 offset = 0;
    u64 size = 0;
};

struct BfzReadChunk {
    u64 unpackedOffset = 0;
    u64 fileOffset = 0;
    u64 checksum = 0;
    u32 size = 0;
    u32 packedSize = 0;
};

class BfzReader {
public:
    explicit BfzReader(const std::filesystem::path& path, bool checkChecksums = true);  // throws Gear::LoadError

    BfzType type() const { return type_; }
    const std::vector<BfzReadEntry>& entries() const { return entries_; }
    const std::vector<BfzReadChunk>& chunks() const { return chunks_; }
    u64 fileSize() const { return fileSize_; }

    std::vector<u8> read(const BfzReadEntry& entry) const;  // throws Gear::LoadError
    std::vector<u8> decodeChunk(const BfzReadChunk& chunk) const;

private:
    std::filesystem::path path_;
    bool checkChecksums_;
    BfzType type_ = BfzType::Lzo;
    u64 fileSize_ = 0;
    std::vector<BfzReadEntry> entries_;
    std::vector<BfzReadChunk> chunks_;  // sorted by unpacked offset
    mutable size_t cachedChunk_ = SIZE_MAX;
    mutable std::vector<u8> cached_;
};

}  // namespace Host::DataPack
