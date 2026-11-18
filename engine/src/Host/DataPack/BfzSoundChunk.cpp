#include "DataPack/BfzSoundChunk.h"

#include <algorithm>

namespace Host::DataPack {

namespace {

constexpr u8 kSegmentStored = 0;
constexpr u8 kSegmentFlac = 1;
constexpr size_t kSegmentHeaderBytes = 12;
constexpr size_t kMinFlacBytes = 4096;  // a shorter PCM run is stored: FLAC's own headers would outweigh it
constexpr u32 kMaxFlacChannels = 8;
constexpr u32 kBytesPerSample = 2;  // PCM16

void appendU32(std::vector<u8>& out, u32 value) {
    for (int i = 0; i < 4; i++) out.push_back(u8(value >> (8 * i)));
}

void appendSegment(std::vector<u8>& out, u8 codec, u32 unpackedSize, std::span<const u8> stored) {
    out.push_back(codec);
    out.insert(out.end(), 3, 0);
    appendU32(out, unpackedSize);
    appendU32(out, u32(stored.size()));
    out.insert(out.end(), stored.begin(), stored.end());
}

}  // namespace

std::vector<u8> soundChunkCompress(std::span<const u8> chunk, u64 unpackedOffset, std::span<const PcmRange> ranges) {
    struct Segment {
        size_t begin, end;
        const PcmFormat* format;  // null: stored
    };

    std::vector<Segment> segments;
    size_t position = 0;
    const u64 chunkEnd = unpackedOffset + chunk.size();
    for (const PcmRange& range : ranges) {
        if (range.offset + range.size <= unpackedOffset || range.offset >= chunkEnd) continue;
        if (range.format.channels == 0 || range.format.channels > kMaxFlacChannels) continue;

        // The overlap, cut to whole sample frames counted from the wave's first sample
        const u64 frame = u64(range.format.channels) * kBytesPerSample;
        const u64 from = std::max(range.offset, unpackedOffset);
        const u64 to = std::min(range.offset + range.size, chunkEnd);
        const u64 first = range.offset + (from - range.offset + frame - 1) / frame * frame;
        const u64 last = range.offset + (to - range.offset) / frame * frame;
        if (last <= first || last - first < kMinFlacBytes) continue;

        const size_t begin = size_t(first - unpackedOffset), end = size_t(last - unpackedOffset);
        if (begin < position) continue;  // overlapping ranges: the first one wins
        if (begin > position) segments.push_back({position, begin, nullptr});
        segments.push_back({begin, end, &range.format});
        position = end;
    }

    if (position < chunk.size()) segments.push_back({position, chunk.size(), nullptr});

    std::vector<u8> out;
    out.reserve(chunk.size() / 2);
    appendU32(out, u32(segments.size()));
    for (const Segment& segment : segments) {
        const std::span<const u8> bytes = chunk.subspan(segment.begin, segment.end - segment.begin);
        if (segment.format) {
            const std::vector<u8> flac = flacEncode(bytes, *segment.format);
            if (flac.size() < bytes.size()) {
                appendSegment(out, kSegmentFlac, u32(bytes.size()), flac);
                continue;
            }
        }

        appendSegment(out, kSegmentStored, u32(bytes.size()), bytes);
    }

    return out;
}

std::vector<u8> soundChunkDecompress(std::span<const u8> chunk, size_t size) {
    if (chunk.size() < 4) throw Gear::LoadError("sound chunk: too short");
    const u32 count = Gear::readU32(chunk.data());
    std::vector<u8> out;
    out.reserve(size);
    size_t position = 4;

    for (u32 i = 0; i < count; i++) {
        if (position + kSegmentHeaderBytes > chunk.size()) throw Gear::LoadError("sound chunk: segment past the end");
        const u8 codec = chunk[position];
        const u32 unpacked = Gear::readU32(chunk.data() + position + 4);
        const u32 stored = Gear::readU32(chunk.data() + position + 8);
        position += kSegmentHeaderBytes;
        if (position + stored > chunk.size() || out.size() + unpacked > size) {
            throw Gear::LoadError("sound chunk: segment past the end");
        }

        const std::span<const u8> bytes = chunk.subspan(position, stored);
        if (codec == kSegmentStored) {
            if (stored != unpacked) throw Gear::LoadError("sound chunk: stored segment of the wrong size");
            out.insert(out.end(), bytes.begin(), bytes.end());
        } else if (codec == kSegmentFlac) {
            const std::vector<u8> pcm = flacDecode(bytes, unpacked);
            out.insert(out.end(), pcm.begin(), pcm.end());
        } else {
            throw Gear::LoadError(Gear::format("sound chunk: unknown segment codec %u", codec));
        }

        position += stored;
    }

    if (out.size() != size) throw Gear::LoadError("sound chunk: wrong unpacked size");
    return out;
}

}  // namespace Host::DataPack
