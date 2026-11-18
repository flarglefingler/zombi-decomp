#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "DataPack/Progress.h"

// Proving a data pack (data-optimiser.md 5.4). Every content is rebuilt from its chunks (each chunk's XXH64 checked
// on the way):
//   an exact content (no transform) must hash (SHA-256) to the digest the index recorded from the original;
//   a derived content (ASTC from BC, lossy sound) is checked by its chunks' checksums and by parsing as a .tdt or wave
//     of the recorded size: its bytes are not the original's by design;
//   a content with a tier left out of the package is counted as absent, its present chunks still checked.
// With the retail folder, every archive entry is read again through LyN::BigFile::Archive and its SHA-256 compared
// with the digest of the content the index gives it, and the archive list with the index's: the pack against the
// source, not only against itself.
// Ours.

namespace Host::DataPack {

struct VerifyOptions {
    std::optional<std::filesystem::path> dataDir;
    unsigned threads = 0;
};

struct VerifyResult {
    u64 contents = 0;
    u64 exact = 0;     // rebuilt byte for byte
    u64 derived = 0;   // transformed, checked by checksums and parse
    u64 absent = 0;    // a tier not in the package
    u64 bytesRebuilt = 0;
    u64 sourceEntries = 0;  // archive entries compared with the retail folder
    u64 sourceBytes = 0;
    std::vector<std::string> failures;  // one line each; empty when the pack is good
    bool ok() const { return failures.empty(); }
};

// Throws Gear::LoadError (no index) or Cancelled; a content that fails is a line of `failures`, not a throw.
VerifyResult verifyPack(const std::filesystem::path& folder, const VerifyOptions& options, const ProgressSink& progress,
                        const CancelToken& cancel);

}  // namespace Host::DataPack
