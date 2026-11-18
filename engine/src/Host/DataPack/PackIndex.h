#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "DataPack/Hashing.h"
#include "Gear/Types.h"

// The index of a data pack (docs/after-finishing/data-optimiser.md 5): what was packed, from where, and where each
// stored piece lies. One file, `zdpack.index`, written last (by a rename) so a pack without it is never taken for a
// finished one. Its tables:
//   PackHeader     the format version, the target, the package settings and a summary of the source folder.
//   SegmentRow     one segment file (`<family>_NNN.seg`) and its size.
//   ArchiveRow     one original .bfz: its name and its run of entry rows (the key's archives, kept for the exe's
//                  per-archive lookup rule).
//   EntryRow       one archive entry: key, name, and the content it holds.
//   ContentRow     one unique content: the SHA-256 of its original bytes, size, kind, transform, texture class, and
//                  its run of chunk rows.
//   ChunkRow       one stored piece: where it lies (segment, offset), its codec, its role in the content (header,
//                  mip level, PCM...), its tier, sizes and the XXH64 of the stored bytes.
// Ours: nothing in the original stores data this way.

namespace Host::DataPack {

constexpr u32 kIndexMagic = 0x4B50445A;  // "ZDPK"
constexpr u32 kIndexVersion = 1;
constexpr const char* kIndexFileName = "zdpack.index";
constexpr u32 kAbsentSegment = 0xFFFFFFFF;  // a chunk whose segment the package left out (an omitted tier)

enum class Target : u8 {
    Desktop = 0,  // every byte as retail
    Mobile = 1,   // textures re-encoded as ASTC from the BC data
};

enum class ContentKind : u8 {
    Other = 0,
    Texture = 1,   // .tdt
    Sound = 2,     // .son (RIFF/WAVE PCM16)
    Geometry = 3,  // .geo
    Video = 4,     // .bik
};

// How the stored content relates to the original bytes
enum class Transform : u8 {
    None = 0,         // rebuilt byte for byte
    AstcFromBc = 1,   // a .tdt whose levels were decoded from BC and re-encoded as ASTC (mobile target)
    LossySound = 2,   // a .son whose PCM is stored lossy (the optional evaluation flag)
};

enum class Codec : u8 {
    Raw = 0,
    Zstd = 1,    // one zstd frame
    Flac = 2,    // a FLAC stream of the PCM16 payload of a wave
    Vorbis = 3,  // an Ogg Vorbis stream of the PCM16 payload (lossy, optional)
};

// What a chunk is within its content; the content is rebuilt by concatenating its chunks in order
enum class PieceRole : u8 {
    Whole = 0,          // the whole content (or one frame-sized part of it, in order)
    TextureHeader = 1,  // resource header + .tdt header up to the first level's pixels
    TextureLevel = 2,   // one mip level (with its 4-byte size prefix when it is not the first level)
    TextureTail = 3,    // what follows the last level (the reference table)
    WavePrefix = 4,     // the resource header and every RIFF byte before the PCM payload
    WavePcm = 5,        // the PCM payload
    WaveSuffix = 6,     // any bytes after the PCM payload
};

// The tiers (data-optimiser.md 6.1): Base holds everything always resident (Mip2 and smaller included)
enum class Tier : u8 {
    Base = 0,
    Mip1 = 1,
    Mip0 = 2,
};

// The class a texture is given from what references it (TexturePolicy.h)
enum class TextureClass : u8 {
    None = 0,  // not a texture
    UserInterface = 1,
    Screen = 2,
    Unreferenced = 3,
    Gamecode = 4,
    MaterialOther = 5,
    Particle = 6,
    LightCookie = 7,
    World = 8,
    Lightmap = 9,
};

struct PackHeader {
    Target target = Target::Desktop;
    u8 heldBackLevels = 1;     // how many top levels of a tiered texture are held back (Mip0, then Mip1)
    bool flacSound = true;     // sound PCM stored as FLAC
    bool lossySound = false;   // the optional lossy evaluation flag was used
    u8 lossyQuality = 0;       // its Vorbis quality, times 10
    u8 zstdLevel = 19;
    bool omittedTiers = false;  // some held-back chunks are absent (a reduced package)
    u32 sourceArchiveCount = 0;
    u64 sourceBytes = 0;  // the archives' file sizes
    Digest sourceDigest{};  // SHA-256 over the sorted (archive name, size) list
    std::string policyText;  // the texture policy table as it was used, one row per line
};

struct SegmentRow {
    std::string fileName;
    u64 size = 0;
};

struct ArchiveRow {
    std::string name;
    u32 firstEntry = 0;
    u32 entryCount = 0;
};

struct EntryRow {
    u32 key = 0;
    u32 content = 0;
    std::string name;
};

struct ContentRow {
    Digest digest{};  // of the original bytes
    u64 size = 0;     // original size
    u64 storedOriginalSize = 0;  // the size of what the reader returns (differs from `size` for a transform)
    ContentKind kind = ContentKind::Other;
    Transform transform = Transform::None;
    TextureClass textureClass = TextureClass::None;
    u8 textureFormat = 0;  // the .tdt format byte as stored (an ASTC code for the mobile target)
    u32 firstChunk = 0;
    u32 chunkCount = 0;
};

struct ChunkRow {
    u32 segment = kAbsentSegment;
    u64 offset = 0;
    u32 storedSize = 0;
    u32 originalSize = 0;  // bytes this piece contributes to the rebuilt content
    Codec codec = Codec::Raw;
    PieceRole role = PieceRole::Whole;
    Tier tier = Tier::Base;
    u8 level = 0;  // the mip level, for TextureLevel
    u64 checksum = 0;  // XXH64 of the stored bytes
};

struct PackIndex {
    PackHeader header;
    std::vector<SegmentRow> segments;
    std::vector<ArchiveRow> archives;
    std::vector<EntryRow> entries;
    std::vector<ContentRow> contents;
    std::vector<ChunkRow> chunks;

    void save(const std::filesystem::path& path) const;  // throws Gear::LoadError
    static PackIndex load(const std::filesystem::path& path);  // throws Gear::LoadError
};

const char* targetName(Target target);
const char* contentKindName(ContentKind kind);
const char* textureClassName(TextureClass textureClass);
const char* tierName(Tier tier);

}  // namespace Host::DataPack
