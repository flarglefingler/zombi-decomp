#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "BigFile/Archive.h"
#include "DataPack/PackIndex.h"

// Reading a data pack (data-optimiser.md 8): the index loaded, keys looked up the way LyN::BigFile::Library looks
// them up (the first archive's entry wins), and a content rebuilt by decoding its chunks in order, or just the part of
// it a byte range needs: only the chunks the range touches, and a FLAC payload decoded from its nearest seek point
// (what a streamed wave's ranged reads need). Every chunk's XXH64 is checked as it is read. Thread safe: the reader
// opens each segment once (LyN::BigFile::OpenFile, positional reads). It keeps its own descriptors rather than the
// engine's pool (LyN::BigFile::OpenFiles), which is keyed by path and would go on reading a segment that a later pack
// replaced.
// This is the library's reader, used by verify and the tests; the engine's reader is a later phase.
// Ours.

namespace Host::DataPack {

class PackReader {
public:
    explicit PackReader(std::filesystem::path folder);  // throws Gear::LoadError

    const PackIndex& index() const { return index_; }
    const std::filesystem::path& folder() const { return folder_; }

    std::optional<u32> contentOf(u32 key) const;
    std::string nameOf(u32 key) const;  // "" if unknown

    bool contentPresent(u32 content) const;  // false when a chunk's tier was left out of the package

    // The content's bytes: the original's, or for a transformed content (ASTC, lossy sound) the derived file.
    // Throws Gear::LoadError (a missing tier, a bad checksum, a decode failure).
    std::vector<u8> readContent(u32 content) const;
    std::vector<u8> readContentRange(u32 content, u64 offset, u64 size) const;

    // A chunk's stored bytes, checked against its XXH64. Throws Gear::LoadError.
    std::vector<u8> readStored(u32 chunk) const;

private:
    std::vector<u8> decodeChunk(u32 chunk, const std::vector<u8>& stored) const;

    std::filesystem::path folder_;
    PackIndex index_;
    std::unordered_map<u32, u32> keyContent_;
    std::unordered_map<u32, u32> keyEntry_;
    std::vector<std::unique_ptr<LyN::BigFile::OpenFile>> segments_;
};

}  // namespace Host::DataPack
