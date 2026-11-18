#include "DataPack/BfzWriter.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <numeric>

#include "DataPack/Hashing.h"
#include "DataPack/LzmaChunk.h"
#include "DataPack/LzoEncode.h"
#include "DataPack/ParallelFor.h"

namespace Host::DataPack {

namespace {

constexpr u32 kHeaderVersion = 5;
constexpr u32 kHeaderWord0C = 3;
constexpr u32 kHeaderWord14 = 3;
constexpr u32 kOneTable = 1;
constexpr size_t kChunksPerBatch = 4;  // chunks handed to a worker at a time

void putU32(std::vector<u8>& out, size_t at, u32 value) {
    for (int i = 0; i < 4; i++) out[at + i] = u8(value >> (8 * i));
}

void putU64(std::vector<u8>& out, size_t at, u64 value) {
    putU32(out, at, u32(value));
    putU32(out, at + 4, u32(value >> 32));
}

void appendU32(std::vector<u8>& out, u32 value) {
    for (int i = 0; i < 4; i++) out.push_back(u8(value >> (8 * i)));
}

void appendU64(std::vector<u8>& out, u64 value) {
    appendU32(out, u32(value));
    appendU32(out, u32(value >> 32));
}

// u32 count, padding, u64 -1: the head of the file, folder and chunk tables
void appendTableHead(std::vector<u8>& out, u32 count) {
    appendU32(out, count);
    appendU32(out, kBfzPadding);
    appendU64(out, ~u64(0));
}

// A name slot's first 0x40 bytes: the name, a NUL, 0x7F up to byte 0x3E, then a 0
void appendName(std::vector<u8>& out, const std::string& name) {
    const size_t length = std::min(name.size(), kBfzNameBytes - 1);
    out.insert(out.end(), name.begin(), name.begin() + long(length));
    if (length < kBfzNameBytes - 1) {
        out.push_back(0);
        out.insert(out.end(), kBfzNameBytes - 2 - length, kBfzPaddingByte);
    }

    out.push_back(0);
}

u32 chunkCountFor(u64 unpackedBytes) { return u32((unpackedBytes + kBfzChunkBytes - 1) / kBfzChunkBytes); }

u64 tablesEnd(size_t entryCount, u32 chunkCount) {
    const u64 files = kBfzHeaderBytes;
    const u64 folders = files + kBfzTableHeaderBytes + entryCount * (kBfzFileRowBytes + kBfzNameSlotBytes);
    const u64 chunks = folders + kBfzTableHeaderBytes + kBfzNameSlotBytes;
    return chunks + kBfzTableHeaderBytes + u64(bfzChunkCapacity(chunkCount)) * kBfzChunkRowBytes;
}

}  // namespace

const char* bfzTypeName(BfzType type) {
    switch (type) {
        case BfzType::Stored:
            return "stored";
        case BfzType::Not:
            return "not";
        case BfzType::Lzo:
            return "lzo";
        case BfzType::Lzma:
            return "lzma";
        case BfzType::FlacSound:
            return "flac-sound";
    }

    return "?";
}

u64 bfzDataStart(size_t entryCount, u32 chunkCount) { return tablesEnd(entryCount, chunkCount); }

BfzChunkEncoder bfzEncoderFor(BfzType type) {
    switch (type) {
        case BfzType::Stored:
            return [](std::span<const u8> chunk, u64) { return std::vector<u8>(chunk.begin(), chunk.end()); };
        case BfzType::Lzo:
            return [](std::span<const u8> chunk, u64) { return lzo1xCompress(chunk); };
        case BfzType::Lzma:
            return [](std::span<const u8> chunk, u64) { return lzmaChunkCompress(chunk); };
        case BfzType::Not:
        case BfzType::FlacSound:
            break;
    }

    throw Gear::LoadError(Gear::format("no plain encoder for archive type %s", bfzTypeName(type)));
}

BfzWriteResult writeBfz(const std::filesystem::path& path, BfzType type, std::span<const u64> slotSizes,
                        std::span<const BfzEntryRow> entries, std::span<const u8> data, const BfzChunkEncoder& encoder,
                        unsigned threads) {
    const u64 unpackedBytes = std::accumulate(slotSizes.begin(), slotSizes.end(), u64(0));
    if (unpackedBytes != data.size()) throw Gear::LoadError("bfz writer: the slots' sizes don't add up to the data");

    const u32 chunkCount = chunkCountFor(unpackedBytes);
    const u32 capacity = bfzChunkCapacity(chunkCount);
    const u64 dataStart = tablesEnd(entries.size(), chunkCount);

    std::vector<u64> slotOffsets(slotSizes.size());
    for (size_t slot = 0, offset = dataStart; slot < slotSizes.size(); offset += slotSizes[slot], slot++) {
        slotOffsets[slot] = offset;
    }

    // The files in ascending offset order (and by key for a shared slot), as the retail tables list them
    std::vector<size_t> order(entries.size());
    std::iota(order.begin(), order.end(), size_t(0));
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        if (entries[a].slot != entries[b].slot) return entries[a].slot < entries[b].slot;
        return entries[a].key < entries[b].key;
    });

    for (const BfzEntryRow& entry : entries) {
        if (entry.slot >= slotSizes.size()) throw Gear::LoadError("bfz writer: an entry names a missing slot");
    }

    // The chunks, encoded on the workers
    std::vector<std::vector<u8>> packed(chunkCount);
    parallelFor(chunkCount, threads, kChunksPerBatch, [&](size_t chunk) {
        const u64 begin = u64(chunk) * kBfzChunkBytes;
        const u64 size = std::min<u64>(kBfzChunkBytes, unpackedBytes - begin);
        packed[chunk] = encoder(data.subspan(begin, size), dataStart + begin);
    });

    // The header and the tables
    const u64 filesOffset = kBfzHeaderBytes;
    const u64 foldersOffset =
        filesOffset + kBfzTableHeaderBytes + entries.size() * (kBfzFileRowBytes + kBfzNameSlotBytes);
    const u64 chunksOffset = foldersOffset + kBfzTableHeaderBytes + kBfzNameSlotBytes;

    std::vector<u8> head(kBfzHeaderBytes, 0);
    putU32(head, 0x00, kBfzMagic);
    putU32(head, kBfzVersionOffset, kHeaderVersion);
    putU32(head, kBfzTypeOffset, u32(type));
    putU32(head, 0x0C, kHeaderWord0C);
    putU32(head, kBfzChunkSizeOffset, kBfzChunkBytes);
    putU32(head, 0x14, kHeaderWord14);
    putU32(head, 0x18, kOneTable);
    putU32(head, 0x1C, kOneTable);
    putU32(head, kBfzChunkBlocksOffset, kOneTable);
    putU32(head, 0x24, kBfzPadding);
    putU64(head, kBfzFilesOffset, filesOffset);
    putU64(head, kBfzFoldersOffset, foldersOffset);
    putU64(head, kBfzChunksOffset, chunksOffset);
    putU32(head, kBfzFileCountOffset, u32(entries.size()));
    putU32(head, 0x44, kOneTable);
    putU32(head, kBfzChunkCapacityOffset, capacity);
    putU32(head, 0x4C, u32(entries.size()));
    putU32(head, 0x50, kOneTable);
    putU32(head, kBfzChunkCountOffset, chunkCount);
    for (size_t at = 0x58; at < 0x68; at += 4) putU32(head, at, 0xFFFFFFFF);
    putU32(head, 0x68, kBfzHeaderConstant);

    appendTableHead(head, u32(entries.size()));
    for (size_t index : order) {
        const BfzEntryRow& entry = entries[index];
        appendU64(head, slotOffsets[entry.slot]);
        appendU64(head, slotSizes[entry.slot]);
        appendU32(head, entry.key);
        appendU32(head, kBfzPadding);
    }

    for (size_t i = 0; i < order.size(); i++) {
        const BfzEntryRow& entry = entries[order[i]];
        appendName(head, entry.name);
        appendU64(head, slotSizes[entry.slot]);
        appendU64(head, 0);
        appendU64(head, kBfzNameFlags);
        appendU32(head, i == 0 ? 0xFFFFFFFF : u32(i - 1));
        appendU32(head, kBfzPadding);
    }

    appendTableHead(head, 1);
    appendName(head, "Root");
    appendU64(head, ~u64(0));
    appendU32(head, 0xFFFFFFFF);
    appendU32(head, entries.empty() ? 0xFFFFFFFF : u32(entries.size() - 1));
    appendU32(head, kBfzFolderFlags);
    appendU32(head, capacity);
    appendU32(head, kBfzPadding);
    appendU32(head, 0xFFFFFFFF);

    appendTableHead(head, capacity);
    u64 fileOffset = dataStart;
    for (u32 chunk = 0; chunk < chunkCount; chunk++) {
        const u64 begin = u64(chunk) * kBfzChunkBytes;
        const u64 size = std::min<u64>(kBfzChunkBytes, unpackedBytes - begin);
        appendU64(head, dataStart + begin);
        appendU64(head, fileOffset);
        appendU64(head, xxh64(data.subspan(begin, size)));
        appendU32(head, u32(size));
        appendU32(head, u32(packed[chunk].size()));
        fileOffset += packed[chunk].size();
    }

    head.insert(head.end(), size_t(capacity - chunkCount) * kBfzChunkRowBytes, kBfzUnusedRowByte);
    if (head.size() != dataStart) throw Gear::LoadError("bfz writer: the tables' size is not the one planned");

    // Written under a temporary name, then renamed
    const std::filesystem::path temporary = path.string() + ".tmp";
    std::FILE* file = std::fopen(temporary.c_str(), "wb");
    if (!file) throw Gear::LoadError("can't create " + temporary.string());
    bool good = std::fwrite(head.data(), 1, head.size(), file) == head.size();
    for (const std::vector<u8>& chunk : packed) {
        good = good && std::fwrite(chunk.data(), 1, chunk.size(), file) == chunk.size();
    }

    good = std::fclose(file) == 0 && good;
    if (!good) throw Gear::LoadError("can't write " + temporary.string());
    std::filesystem::rename(temporary, path);

    BfzWriteResult result;
    result.fileBytes = fileOffset;
    result.unpackedBytes = unpackedBytes;
    result.chunks = chunkCount;
    result.dataStart = dataStart;
    return result;
}

}  // namespace Host::DataPack
