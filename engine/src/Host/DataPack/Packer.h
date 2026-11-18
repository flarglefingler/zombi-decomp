#pragma once

#include <filesystem>
#include <optional>

#include "DataPack/PackIndex.h"
#include "DataPack/Progress.h"
#include "DataPack/SourceScan.h"
#include "DataPack/TexturePolicy.h"

// Writing a data pack (data-optimiser.md 5): every unique content of a scan cut into pieces (a .tdt by mip level, a
// wave into its prefix, PCM and suffix, anything else into 512 KiB parts), each piece encoded (zstd, FLAC, or the
// optional Vorbis; raw when that is not smaller), appended to the segment files of its tier and kind, and the index
// written last. Contents are encoded on worker threads in windows and written in content order, so the same source and
// options give the same pack.
//   planPack  what a pack would need on disk before anything is written: the upper bound (every content stored as it
//             is, plus the index), an estimate from encoding a sample of each kind, and the free space.
//   pack      writes the pack. An output folder that already holds a finished pack is refused unless `replace` is set;
//             leftovers of an unfinished run (segments, no index) are removed first.
// Ours.

namespace Host::DataPack {

struct PackOptions {
    std::filesystem::path output;
    Target target = Target::Desktop;
    u8 heldBackLevels = 1;  // the package setting: the top level only (the exe's one deferred level), or up to 2
    int zstdLevel = 19;
    bool flacSound = true;
    std::optional<float> lossyVorbisQuality;  // the optional lossy evaluation flag; never on by default
    bool omitHeldBack = false;                // leave the held-back levels out of the package
    float astcQuality = 60.0f;                // astcenc effort, for the mobile target
    unsigned threads = 0;
    bool replace = false;
};

struct PackPlan {
    u64 contents = 0;
    u64 inputBytes = 0;       // the unique contents' original bytes
    u64 bytesUpperBound = 0;  // nothing compresses: originals, codec overhead and the index
    u64 bytesEstimate = 0;    // from a sample encoded with the options
    u64 freeBytes = 0;        // on the output's volume
    // The estimate plus a quarter: on the retail data the sample's estimate came out 8% under the pack (4.08 against
    // 4.43 GiB), so the margin is three times that
    bool fits() const { return freeBytes >= bytesEstimate + bytesEstimate / 4; }
};

struct PackResult {
    u64 contents = 0;
    u64 chunks = 0;
    u64 storedBytes = 0;  // segments written
    u64 omittedBytes = 0;  // held-back pieces left out
    u64 indexBytes = 0;
};

PackPlan planPack(const SourceScan& scan, const std::vector<TextureDecision>& decisions, const PackOptions& options);

// Throws Gear::LoadError (an output that can't be written, a refused folder, too little space) or Cancelled.
PackResult pack(const SourceScan& scan, const std::vector<TextureDecision>& decisions, const PackOptions& options,
                const ProgressSink& progress, const CancelToken& cancel);

// One content's pieces, encoded (what pack writes; the sample of planPack and the tests use it too)
struct EncodedPiece {
    PieceRole role = PieceRole::Whole;
    Tier tier = Tier::Base;
    u8 level = 0;
    Codec codec = Codec::Raw;
    u32 originalSize = 0;
    std::vector<u8> stored;
};

struct EncodedContent {
    Transform transform = Transform::None;
    u64 storedOriginalSize = 0;
    u8 textureFormat = 0;
    std::vector<EncodedPiece> pieces;
};

class AstcEncoder;
EncodedContent encodeContent(const SourceContent& content, const std::vector<u8>& bytes,
                             const TextureDecision& decision, const PackOptions& options, AstcEncoder* astc);

}  // namespace Host::DataPack
