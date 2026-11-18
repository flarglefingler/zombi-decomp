#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "BigFile/Archive.h"
#include "DataPack/Hashing.h"
#include "DataPack/PackIndex.h"
#include "DataPack/Progress.h"
#include "DataPack/TextureLayout.h"
#include "DataPack/WaveLayout.h"
#include "Resource/ResourceContainer.h"

// The scan of a retail Data folder (data-optimiser.md 3 and 9): every archive opened through the engine's own reader
// (LyN::BigFile::Archive), every entry read and hashed (SHA-256), the entries grouped into unique contents in the
// order they first occur, and each content looked at once: its kind, a .tdt's level layout, a wave's PCM layout, a
// resource's reference table and, for a material (.mta), its layers' classes and texture slots (LyN::K3D's own
// parser). The folder is only read.
// Ours.

namespace Host::DataPack {

struct MaterialLayerInfo {
    std::string className;
    std::vector<u32> textureSlots;
    bool alphaTest =
        false;  // BasicRabbids / SplashRabbids flag 0x40: USE_ALPHATEST (DXT1_ALPHATEST with a DXT1 diffuse)
};

struct SourceContent {
    Digest digest{};
    u64 size = 0;
    ContentKind kind = ContentKind::Other;
    u32 archive = 0;  // where it first occurs
    u32 entry = 0;    // index in that archive's entries()
    u32 copies = 0;   // archive entries holding it
    std::string name;  // the first entry's name
    std::optional<TextureLayout> texture;
    std::optional<WaveLayout> wave;
    std::vector<LyN::Resource::Ref> refs;  // a resource's reference table (not kept for textures, sound and video)
    std::vector<MaterialLayerInfo> materialLayers;  // a .mta's layers
};

struct SourceArchive {
    std::string name;
    u64 fileSize = 0;
    std::unique_ptr<LyN::BigFile::Archive> archive;
    std::vector<u32> entryContents;  // per entry of archive->entries(): its content
};

struct ScanOptions {
    unsigned threads = 0;  // 0: the machine's
};

struct SourceScan {
    std::filesystem::path dataDir;
    std::vector<SourceArchive> archives;
    std::vector<SourceContent> contents;
    std::unordered_map<u32, u32> keyContent;  // key -> content (the first archive's copy, as LyN::BigFile::Library)
    u64 keysWithDifferingCopies = 0;  // keys whose copies are not all the same bytes (0 in the shipped data)
    u64 sourceBytes = 0;
    Digest sourceDigest{};

    std::vector<u8> readContent(u32 content) const;  // the original bytes, from the archive it first occurs in
    std::string extensionOf(u32 key) const;          // lower case, without the dot; "" when unknown
    std::unordered_map<u32, std::string> keyNames;   // key -> the first entry's name
};

// Throws Gear::LoadError (an archive that can't be read) or Cancelled.
SourceScan scanSource(const std::filesystem::path& dataDir, const ScanOptions& options, const ProgressSink& progress,
                      const CancelToken& cancel);

}  // namespace Host::DataPack
