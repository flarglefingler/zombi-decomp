#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "DataPack/BfzFormat.h"
#include "DataPack/BfzWriter.h"
#include "DataPack/PackIndex.h"
#include "DataPack/Progress.h"
#include "DataPack/SourceScan.h"
#include "DataPack/TexturePolicy.h"

// The data optimiser's .bfz target (data-optimiser.md 13): a Data folder of retail-format archives that the engine's
// reader (LyN::BigFile::Archive), zd_dump and the Python tools read as they read the retail one.
//   dedup        every unique content is stored once. A content found in one archive family (Gen_Common, SndStream_Common,
//                Video_Common, Wor_<key>: an archive's name without its part number) stays in that family; one found
//                in several goes to the first common family it is in, or Gen_Common. Its keys follow it; keys holding the
//                same bytes share one stored copy (one offset). The exe sees the commons at all times and a level's own
//                archive while the level is loaded, so every key stays where the exe would find it.
//   parts        a family's contents in first-occurrence order, cut into parts of at most 256 MiB of source bytes
//                (`<family>_<N>.lin.bfz`, the retail parts are at most 253 MiB).
//   profiles     compatible: every archive LZO (type 7, our clean-room encoder), so every reader takes it. compact:
//                each family's contents grouped by codec into their own parts: textures LZO (or LZMA with
//                `lzmaTextures`), waves the FLAC sound chunks (type 16, ours), video stored (type 1), the rest LZMA
//                (type 8, the exe's); only our tools' reader (BfzReader) decodes all of them.
//   mobile       BC textures re-encoded as ASTC (AstcTexture.h) and, where the policy holds a level back
//                (TexturePolicy.h), the top level split off (splitTopLevel): the reduced .tdt stays with its keys and
//                the top level goes to Mip0_Common as `<texture>.mip0` entries, one per key of the texture, with new
//                keys from 0x0F700001 (the Wii U's range; checked against every retail key). A name two different
//                textures would share gets the texture's key: `<texture>.<KEY>.mip0`. `omitHeldBack` leaves
//                Mip0_Common out.
//   loose files  every other file of the folder (SoundHeaders.bin, data.inf) copied as it is.
// The desktop target holds nothing back (the Mac engine does not load .mip0 yet): its textures are complete.
// Ours.

namespace Host::DataPack {

enum class BfzProfile : u8 {
    Compatible = 0,
    Compact = 1,
};

constexpr u32 kMip0FirstKey = 0x0F700001;

struct BfzOptions {
    std::filesystem::path output;
    Target target = Target::Desktop;
    BfzProfile profile = BfzProfile::Compatible;
    bool omitHeldBack = false;   // mobile: leave Mip0_Common out of the folder
    bool lzmaTextures = false;   // compact: textures LZMA too
    float astcQuality = 60.0f;
    unsigned threads = 0;
    bool replace = false;
};

// What a stored slot holds of its content
enum class BfzSlotPart : u8 {
    Whole = 0,
    Reduced = 1,   // the .tdt without its top level
    TopLevel = 2,  // the top level (a .mip0)
};

struct BfzSlotPlan {
    u32 content = 0;
    BfzSlotPart part = BfzSlotPart::Whole;
};

struct BfzArchivePlan {
    std::string fileName;
    std::string family;
    BfzType type = BfzType::Lzo;
    std::vector<BfzSlotPlan> slots;
    std::vector<BfzEntryRow> entries;
    u64 sourceBytes = 0;  // the slots' contents' original sizes
};

struct BfzPlan {
    std::vector<BfzArchivePlan> archives;  // in writing order (Mip0_Common last)
    std::vector<std::string> looseFiles;
    u64 keys = 0;
    u64 contents = 0;
    u64 splitTextures = 0;
    u64 mip0Entries = 0;
    u64 mip0NamesWithKey = 0;  // .mip0 names that needed the texture's key
};

struct BfzArchiveResult {
    std::string fileName;
    BfzType type = BfzType::Lzo;
    u64 files = 0;
    u64 unpackedBytes = 0;
    u64 fileBytes = 0;
};

struct BfzResult {
    std::vector<BfzArchiveResult> archives;
    u64 fileBytes = 0;       // the archives
    u64 looseBytes = 0;      // the copied loose files
    u64 omittedBytes = 0;    // the top levels left out (unpacked)
};

// The name of a texture's .mip0 entry: `<texture without its extension>.mip0`, or with the texture's key,
// `<texture>.<KEY>.mip0`, when another texture already has the short name (cut to fit a name slot)
std::string mip0EntryName(const std::string& textureName, u32 textureKey, bool withKey);

// Throws Gear::LoadError (a .mip0 key a retail key already has).
BfzPlan planBfz(const SourceScan& scan, const std::vector<TextureDecision>& decisions, const BfzOptions& options);

// Throws Gear::LoadError (an output that can't be written, a folder that already holds archives without `replace`) or
// Cancelled.
BfzResult writeBfzFolder(const SourceScan& scan, const std::vector<TextureDecision>& decisions,
                         const BfzOptions& options, const ProgressSink& progress, const CancelToken& cancel);

}  // namespace Host::DataPack
