#include "DataPack/BfzReader.h"

#include <algorithm>
#include <cstdio>

#include "BigFile/Lzo.h"
#include "DataPack/BfzSoundChunk.h"
#include "DataPack/Hashing.h"
#include "DataPack/LzmaChunk.h"

namespace Host::DataPack {

namespace {

constexpr u32 kUnusedRow = 0xF8F8F8F8;
constexpr size_t kBlockNextOffset = 8;

std::vector<u8> readAt(std::FILE* file, const std::filesystem::path& path, u64 offset, size_t size) {
    std::vector<u8> out(size);
    if (fseeko(file, off_t(offset), SEEK_SET) != 0 || std::fread(out.data(), 1, size, file) != size) {
        throw Gear::LoadError(
            Gear::format("%s: short read at 0x%llx", path.filename().c_str(), (unsigned long long)offset));
    }

    return out;
}

struct File {
    std::FILE* handle;
    explicit File(const std::filesystem::path& path) : handle(std::fopen(path.c_str(), "rb")) {
        if (!handle) throw Gear::LoadError("can't open " + path.string());
    }
    ~File() { std::fclose(handle); }
};

}  // namespace

BfzReader::BfzReader(const std::filesystem::path& path, bool checkChecksums)
    : path_(path), checkChecksums_(checkChecksums) {
    File file(path);
    fileSize_ = std::filesystem::file_size(path);
    const std::vector<u8> header = readAt(file.handle, path, 0, kBfzHeaderBytes);
    if (Gear::readU32(header.data()) != kBfzMagic) throw Gear::LoadError(path.filename().string() + ": not a .bfz");

    type_ = BfzType(Gear::readU32(&header[kBfzTypeOffset]));
    const u64 filesOffset = Gear::readU64(&header[kBfzFilesOffset]);
    const u32 fileCount = Gear::readU32(&header[kBfzFileCountOffset]);
    const u32 blocks = Gear::readU32(&header[kBfzChunkBlocksOffset]);
    const u32 chunkCount = Gear::readU32(&header[kBfzChunkCountOffset]);

    const std::vector<u8> rows = readAt(file.handle, path, filesOffset + kBfzTableHeaderBytes,
                                        size_t(fileCount) * (kBfzFileRowBytes + kBfzNameSlotBytes));
    for (u32 i = 0; i < fileCount; i++) {
        const u8* row = &rows[size_t(i) * kBfzFileRowBytes];
        const u8* slot = &rows[size_t(fileCount) * kBfzFileRowBytes + size_t(i) * kBfzNameSlotBytes];
        BfzReadEntry entry;
        entry.offset = Gear::readU64(row);
        entry.size = Gear::readU64(row + 8);
        entry.key = Gear::readU32(row + 16);
        const u8* end = std::find(slot, slot + kBfzNameBytes, u8(0));
        entry.name.assign(slot, end);
        entries_.push_back(std::move(entry));
    }

    u64 blockOffset = Gear::readU64(&header[kBfzChunksOffset]);
    u32 taken = 0;
    for (u32 block = 0; block < blocks; block++) {
        const std::vector<u8> head = readAt(file.handle, path, blockOffset, kBfzTableHeaderBytes);
        const u32 count = Gear::readU32(head.data());
        const std::vector<u8> table =
            readAt(file.handle, path, blockOffset + kBfzTableHeaderBytes, size_t(count) * kBfzChunkRowBytes);
        const u32 use = std::min(count, chunkCount - std::min(chunkCount, taken));
        for (u32 i = 0; i < use; i++) {
            const u8* row = &table[size_t(i) * kBfzChunkRowBytes];
            BfzReadChunk chunk;
            chunk.unpackedOffset = Gear::readU64(row);
            chunk.fileOffset = Gear::readU64(row + 8);
            chunk.checksum = Gear::readU64(row + 16);
            chunk.size = Gear::readU32(row + 24);
            chunk.packedSize = Gear::readU32(row + 28);
            if (chunk.size != kUnusedRow) chunks_.push_back(chunk);
        }

        taken += use;
        blockOffset = Gear::readU64(head.data() + kBlockNextOffset);
    }

    std::sort(chunks_.begin(), chunks_.end(),
              [](const BfzReadChunk& a, const BfzReadChunk& b) { return a.unpackedOffset < b.unpackedOffset; });
}

std::vector<u8> BfzReader::decodeChunk(const BfzReadChunk& chunk) const {
    File file(path_);
    const std::vector<u8> packed = readAt(file.handle, path_, chunk.fileOffset, chunk.packedSize);
    std::vector<u8> out;
    switch (type_) {
        case BfzType::Stored:
            out = packed;
            break;
        case BfzType::Not:
            out = packed;
            for (u8& byte : out) byte = u8(~byte);
            break;
        case BfzType::Lzma:
            out = lzmaChunkDecompress(packed, chunk.size);
            break;
        case BfzType::FlacSound:
            out = soundChunkDecompress(packed, chunk.size);
            break;
        default: {
            const u32 type = u32(type_);
            if (type < 4 || type > 7) {
                throw Gear::LoadError(Gear::format("%s: unknown archive type %u", path_.filename().c_str(), type));
            }

            out.resize(chunk.size);
            if (LyN::BigFile::lzo1xDecompress(packed.data(), packed.size(), out.data(), out.size()) !=
                long(chunk.size)) {
                throw Gear::LoadError(Gear::format("%s: bad LZO chunk at 0x%llx", path_.filename().c_str(),
                                                   (unsigned long long)chunk.fileOffset));
            }
        }
    }

    if (out.size() != chunk.size) throw Gear::LoadError(path_.filename().string() + ": chunk of the wrong size");
    if (checkChecksums_ && xxh64(out) != chunk.checksum) {
        throw Gear::LoadError(Gear::format("%s: chunk at 0x%llx fails its checksum", path_.filename().c_str(),
                                           (unsigned long long)chunk.unpackedOffset));
    }

    return out;
}

std::vector<u8> BfzReader::read(const BfzReadEntry& entry) const {
    std::vector<u8> out;
    out.reserve(entry.size);
    u64 position = entry.offset;
    const u64 end = entry.offset + entry.size;
    auto it = std::upper_bound(chunks_.begin(), chunks_.end(), position,
                               [](u64 value, const BfzReadChunk& chunk) { return value < chunk.unpackedOffset; });
    if (it != chunks_.begin()) --it;

    for (; position < end && it != chunks_.end(); ++it) {
        if (it->unpackedOffset > position) break;
        const u64 chunkEnd = it->unpackedOffset + it->size;
        if (chunkEnd <= position) continue;

        const size_t index = size_t(it - chunks_.begin());
        if (cachedChunk_ != index) {
            cached_ = decodeChunk(*it);
            cachedChunk_ = index;
        }

        const u64 take = std::min(end, chunkEnd) - position;
        const u8* from = cached_.data() + (position - it->unpackedOffset);
        out.insert(out.end(), from, from + take);
        position += take;
    }

    if (position != end) {
        throw Gear::LoadError(
            Gear::format("%s: %s not mapped by the chunk table", path_.filename().c_str(), entry.name.c_str()));
    }

    return out;
}

}  // namespace Host::DataPack
