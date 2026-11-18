#include "DataPack/PackIndex.h"

#include <cstdio>
#include <fstream>

#include "DataPack/ZstdFrames.h"

// The index file: a 16-byte header {magic, version, packed size, unpacked size} and one zstd frame holding the
// tables, each a u32 row count and its rows, little-endian, strings as {u32 length, bytes}.

namespace Host::DataPack {

namespace {

constexpr int kIndexZstdLevel = 19;
constexpr size_t kFileHeaderBytes = 16;

class Writer {
public:
    void u8v(u8 value) { bytes_.push_back(value); }
    void u32v(u32 value) {
        for (int i = 0; i < 4; i++) bytes_.push_back(u8(value >> (8 * i)));
    }
    void u64v(u64 value) {
        for (int i = 0; i < 8; i++) bytes_.push_back(u8(value >> (8 * i)));
    }
    void string(const std::string& text) {
        u32v(u32(text.size()));
        bytes_.insert(bytes_.end(), text.begin(), text.end());
    }
    void digest(const Digest& value) { bytes_.insert(bytes_.end(), value.begin(), value.end()); }
    std::vector<u8>& bytes() { return bytes_; }

private:
    std::vector<u8> bytes_;
};

class Reader {
public:
    explicit Reader(const std::vector<u8>& bytes) : bytes_(bytes) {}

    const u8* take(size_t size) {
        if (position_ + size > bytes_.size()) throw Gear::LoadError("data pack index: truncated");
        const u8* at = bytes_.data() + position_;
        position_ += size;
        return at;
    }
    u8 u8v() { return *take(1); }
    u32 u32v() { return Gear::readU32(take(4)); }
    u64 u64v() { return Gear::readU64(take(8)); }
    std::string string() {
        const u32 size = u32v();
        const u8* at = take(size);
        return std::string(reinterpret_cast<const char*>(at), size);
    }
    Digest digest() {
        Digest value;
        std::memcpy(value.data(), take(32), 32);
        return value;
    }
    bool done() const { return position_ == bytes_.size(); }

private:
    const std::vector<u8>& bytes_;
    size_t position_ = 0;
};

}  // namespace

void PackIndex::save(const std::filesystem::path& path) const {
    Writer writer;

    writer.u8v(u8(header.target));
    writer.u8v(header.heldBackLevels);
    writer.u8v(header.flacSound);
    writer.u8v(header.lossySound);
    writer.u8v(header.lossyQuality);
    writer.u8v(header.zstdLevel);
    writer.u8v(header.omittedTiers);
    writer.u32v(header.sourceArchiveCount);
    writer.u64v(header.sourceBytes);
    writer.digest(header.sourceDigest);
    writer.string(header.policyText);

    writer.u32v(u32(segments.size()));
    for (const SegmentRow& row : segments) {
        writer.string(row.fileName);
        writer.u64v(row.size);
    }

    writer.u32v(u32(archives.size()));
    for (const ArchiveRow& row : archives) {
        writer.string(row.name);
        writer.u32v(row.firstEntry);
        writer.u32v(row.entryCount);
    }

    writer.u32v(u32(entries.size()));
    for (const EntryRow& row : entries) {
        writer.u32v(row.key);
        writer.u32v(row.content);
        writer.string(row.name);
    }

    writer.u32v(u32(contents.size()));
    for (const ContentRow& row : contents) {
        writer.digest(row.digest);
        writer.u64v(row.size);
        writer.u64v(row.storedOriginalSize);
        writer.u8v(u8(row.kind));
        writer.u8v(u8(row.transform));
        writer.u8v(u8(row.textureClass));
        writer.u8v(row.textureFormat);
        writer.u32v(row.firstChunk);
        writer.u32v(row.chunkCount);
    }

    writer.u32v(u32(chunks.size()));
    for (const ChunkRow& row : chunks) {
        writer.u32v(row.segment);
        writer.u64v(row.offset);
        writer.u32v(row.storedSize);
        writer.u32v(row.originalSize);
        writer.u8v(u8(row.codec));
        writer.u8v(u8(row.role));
        writer.u8v(u8(row.tier));
        writer.u8v(row.level);
        writer.u64v(row.checksum);
    }

    const std::vector<u8> packed = zstdCompress(writer.bytes(), kIndexZstdLevel);
    Writer fileHeader;
    fileHeader.u32v(kIndexMagic);
    fileHeader.u32v(kIndexVersion);
    fileHeader.u32v(u32(packed.size()));
    fileHeader.u32v(u32(writer.bytes().size()));

    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(fileHeader.bytes().data()), std::streamsize(kFileHeaderBytes));
    out.write(reinterpret_cast<const char*>(packed.data()), std::streamsize(packed.size()));
    out.flush();
    if (!out) throw Gear::LoadError("can't write " + path.string());
}

PackIndex PackIndex::load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) throw Gear::LoadError("can't open " + path.string());
    std::vector<u8> fileHeader(kFileHeaderBytes);
    in.read(reinterpret_cast<char*>(fileHeader.data()), std::streamsize(kFileHeaderBytes));
    if (!in || Gear::readU32(fileHeader.data()) != kIndexMagic)
        throw Gear::LoadError(path.string() + ": not a data pack index");
    if (Gear::readU32(fileHeader.data() + 4) != kIndexVersion) {
        throw Gear::LoadError(path.string() + ": index version " +
                              std::to_string(Gear::readU32(fileHeader.data() + 4)) + " is not " +
                              std::to_string(kIndexVersion));
    }

    std::vector<u8> packed(Gear::readU32(fileHeader.data() + 8));
    in.read(reinterpret_cast<char*>(packed.data()), std::streamsize(packed.size()));
    if (!in) throw Gear::LoadError(path.string() + ": truncated");
    const std::vector<u8> bytes = zstdDecompress(packed, Gear::readU32(fileHeader.data() + 12));

    Reader reader(bytes);
    PackIndex index;
    PackHeader& header = index.header;
    header.target = Target(reader.u8v());
    header.heldBackLevels = reader.u8v();
    header.flacSound = reader.u8v() != 0;
    header.lossySound = reader.u8v() != 0;
    header.lossyQuality = reader.u8v();
    header.zstdLevel = reader.u8v();
    header.omittedTiers = reader.u8v() != 0;
    header.sourceArchiveCount = reader.u32v();
    header.sourceBytes = reader.u64v();
    header.sourceDigest = reader.digest();
    header.policyText = reader.string();

    index.segments.resize(reader.u32v());
    for (SegmentRow& row : index.segments) {
        row.fileName = reader.string();
        row.size = reader.u64v();
    }

    index.archives.resize(reader.u32v());
    for (ArchiveRow& row : index.archives) {
        row.name = reader.string();
        row.firstEntry = reader.u32v();
        row.entryCount = reader.u32v();
    }

    index.entries.resize(reader.u32v());
    for (EntryRow& row : index.entries) {
        row.key = reader.u32v();
        row.content = reader.u32v();
        row.name = reader.string();
    }

    index.contents.resize(reader.u32v());
    for (ContentRow& row : index.contents) {
        row.digest = reader.digest();
        row.size = reader.u64v();
        row.storedOriginalSize = reader.u64v();
        row.kind = ContentKind(reader.u8v());
        row.transform = Transform(reader.u8v());
        row.textureClass = TextureClass(reader.u8v());
        row.textureFormat = reader.u8v();
        row.firstChunk = reader.u32v();
        row.chunkCount = reader.u32v();
    }

    index.chunks.resize(reader.u32v());
    for (ChunkRow& row : index.chunks) {
        row.segment = reader.u32v();
        row.offset = reader.u64v();
        row.storedSize = reader.u32v();
        row.originalSize = reader.u32v();
        row.codec = Codec(reader.u8v());
        row.role = PieceRole(reader.u8v());
        row.tier = Tier(reader.u8v());
        row.level = reader.u8v();
        row.checksum = reader.u64v();
    }

    if (!reader.done()) throw Gear::LoadError(path.string() + ": bytes left after the tables");
    return index;
}

const char* targetName(Target target) { return target == Target::Mobile ? "mobile" : "desktop"; }

const char* contentKindName(ContentKind kind) {
    switch (kind) {
        case ContentKind::Texture:
            return "texture";
        case ContentKind::Sound:
            return "sound";
        case ContentKind::Geometry:
            return "geometry";
        case ContentKind::Video:
            return "video";
        case ContentKind::Other:
            break;
    }

    return "other";
}

const char* textureClassName(TextureClass textureClass) {
    switch (textureClass) {
        case TextureClass::UserInterface:
            return "ui";
        case TextureClass::Screen:
            return "screen";
        case TextureClass::Unreferenced:
            return "unreferenced";
        case TextureClass::Gamecode:
            return "gamecode";
        case TextureClass::MaterialOther:
            return "material-other";
        case TextureClass::Particle:
            return "particle";
        case TextureClass::LightCookie:
            return "lightcookie";
        case TextureClass::World:
            return "world";
        case TextureClass::Lightmap:
            return "lightmap";
        case TextureClass::None:
            break;
    }

    return "-";
}

const char* tierName(Tier tier) {
    switch (tier) {
        case Tier::Mip1:
            return "mip1";
        case Tier::Mip0:
            return "mip0";
        case Tier::Base:
            break;
    }

    return "base";
}

}  // namespace Host::DataPack
