#include "DataPack/PackReader.h"

#include "DataPack/SoundCodecs.h"
#include "DataPack/ZstdFrames.h"

namespace Host::DataPack {

PackReader::PackReader(std::filesystem::path folder) : folder_(std::move(folder)) {
    index_ = PackIndex::load(folder_ / kIndexFileName);
    for (u32 e = 0; e < index_.entries.size(); e++) {
        const EntryRow& entry = index_.entries[e];
        if (entry.content >= index_.contents.size())
            throw Gear::LoadError("data pack index: an entry's content is out of range");
        keyContent_.try_emplace(entry.key, entry.content);
        keyEntry_.try_emplace(entry.key, e);
    }

    for (const ContentRow& content : index_.contents) {
        if (u64(content.firstChunk) + content.chunkCount > index_.chunks.size()) {
            throw Gear::LoadError("data pack index: a content's chunks are out of range");
        }
    }

    for (const ChunkRow& chunk : index_.chunks) {
        if (chunk.segment != kAbsentSegment && chunk.segment >= index_.segments.size()) {
            throw Gear::LoadError("data pack index: a chunk's segment is out of range");
        }
    }

    for (const SegmentRow& segment : index_.segments) {
        segments_.push_back(std::make_unique<LyN::BigFile::OpenFile>(folder_ / segment.fileName));
    }
}

std::optional<u32> PackReader::contentOf(u32 key) const {
    auto found = keyContent_.find(key);
    if (found == keyContent_.end()) return std::nullopt;
    return found->second;
}

std::string PackReader::nameOf(u32 key) const {
    auto found = keyEntry_.find(key);
    return found == keyEntry_.end() ? std::string() : index_.entries[found->second].name;
}

bool PackReader::contentPresent(u32 content) const {
    const ContentRow& row = index_.contents.at(content);
    for (u32 c = row.firstChunk; c < row.firstChunk + row.chunkCount; c++) {
        if (index_.chunks[c].segment == kAbsentSegment) return false;
    }

    return true;
}

std::vector<u8> PackReader::readStored(u32 chunk) const {
    const ChunkRow& row = index_.chunks.at(chunk);
    if (row.segment == kAbsentSegment) {
        throw Gear::LoadError(std::string("data pack: the ") + tierName(row.tier) + " tier is not in this package");
    }

    std::vector<u8> stored = segments_[row.segment]->read(row.offset, row.storedSize);
    if (xxh64(stored) != row.checksum) {
        throw Gear::LoadError("data pack: chunk " + std::to_string(chunk) + " fails its checksum");
    }

    return stored;
}

std::vector<u8> PackReader::decodeChunk(u32 chunk, const std::vector<u8>& stored) const {
    const ChunkRow& row = index_.chunks[chunk];
    switch (row.codec) {
        case Codec::Raw:
            if (stored.size() != row.originalSize) throw Gear::LoadError("data pack: a raw chunk has the wrong size");
            return stored;
        case Codec::Zstd:
            return zstdDecompress(stored, row.originalSize);
        case Codec::Flac:
            return flacDecode(stored, row.originalSize);
        case Codec::Vorbis:
            return vorbisDecode(stored, row.originalSize);
    }

    throw Gear::LoadError("data pack: unknown codec");
}

std::vector<u8> PackReader::readContent(u32 content) const {
    const ContentRow& row = index_.contents.at(content);
    std::vector<u8> bytes;
    bytes.reserve(row.storedOriginalSize);
    for (u32 c = row.firstChunk; c < row.firstChunk + row.chunkCount; c++) {
        const std::vector<u8> piece = decodeChunk(c, readStored(c));
        bytes.insert(bytes.end(), piece.begin(), piece.end());
    }

    if (bytes.size() != row.storedOriginalSize) throw Gear::LoadError("data pack: a content rebuilt to the wrong size");
    return bytes;
}

std::vector<u8> PackReader::readContentRange(u32 content, u64 offset, u64 size) const {
    const ContentRow& row = index_.contents.at(content);
    offset = std::min(offset, row.storedOriginalSize);
    size = std::min(size, row.storedOriginalSize - offset);
    std::vector<u8> bytes;
    bytes.reserve(size);
    const u64 end = offset + size;

    u64 position = 0;
    for (u32 c = row.firstChunk; c < row.firstChunk + row.chunkCount && position < end; c++) {
        const ChunkRow& chunk = index_.chunks[c];
        const u64 chunkEnd = position + chunk.originalSize;
        if (chunkEnd <= offset) {
            position = chunkEnd;
            continue;
        }

        const u64 from = std::max(offset, position) - position;
        const u64 to = std::min(end, chunkEnd) - position;
        if (chunk.codec == Codec::Flac) {
            const std::vector<u8> pcm = flacDecodeRange(readStored(c), chunk.originalSize, from, to - from);
            bytes.insert(bytes.end(), pcm.begin(), pcm.end());
        } else {
            const std::vector<u8> piece = decodeChunk(c, readStored(c));
            bytes.insert(bytes.end(), piece.begin() + std::ptrdiff_t(from), piece.begin() + std::ptrdiff_t(to));
        }

        position = chunkEnd;
    }

    return bytes;
}

}  // namespace Host::DataPack
