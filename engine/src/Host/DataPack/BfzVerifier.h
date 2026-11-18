#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "DataPack/Progress.h"
#include "DataPack/SourceScan.h"

// Proving a .bfz folder against the retail one it was made from (data-optimiser.md 13.6):
//   - every chunk of every archive decoded and its checksum (our XXH64) checked (BfzReader);
//   - every retail key found in exactly one archive, read and compared with the retail content: through the engine's
//     own reader (LyN::BigFile::Archive) when every archive is LZO (the compatible profile), through BfzReader
//     otherwise. Its SHA-256 must be the retail content's ("exact"); a texture with a held-back top level is first put
//     back together with its .mip0 (joinTopLevel) and must then be exact, or, re-encoded as ASTC (the mobile target),
//     parse as a .tdt of the retail one's size, levels and faces ("derived");
//   - every other key must be a .mip0 key (from 0x0F700001, no retail key) that a texture used;
//   - the loose files compared byte for byte.
// bfzSummary lists a folder's archives (type, files, sizes) and the totals by type.
// Ours.

namespace Host::DataPack {

struct BfzVerifyOptions {
    unsigned threads = 0;
};

struct BfzVerifyResult {
    u64 archives = 0;
    u64 chunks = 0;
    u64 keys = 0;       // retail keys checked
    u64 exact = 0;      // byte for byte
    u64 derived = 0;    // ASTC, checked by parse
    u64 joined = 0;     // of those, put back together with a .mip0
    u64 heldBackAbsent = 0;  // a reduced texture whose .mip0 the folder left out
    u64 mip0Entries = 0;
    u64 looseFiles = 0;
    u64 bytesRead = 0;
    bool engineReader = false;  // read through LyN::BigFile::Archive
    std::vector<std::string> failures;
    bool ok() const { return failures.empty(); }
};

// Throws Gear::LoadError (an archive that can't be opened) or Cancelled.
BfzVerifyResult verifyBfzFolder(const std::filesystem::path& folder, const SourceScan& scan,
                                const BfzVerifyOptions& options, const ProgressSink& progress,
                                const CancelToken& cancel);

std::string bfzSummary(const std::filesystem::path& folder);  // throws Gear::LoadError

}  // namespace Host::DataPack
