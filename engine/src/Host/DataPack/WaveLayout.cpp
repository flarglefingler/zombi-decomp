#include "DataPack/WaveLayout.h"

#include <cstring>

#include "DataPack/TextureLayout.h"

namespace Host::DataPack {

namespace {

constexpr size_t kRiffHeaderBytes = 12;  // "RIFF", size, "WAVE"
constexpr size_t kChunkHeaderBytes = 8;  // id, size
constexpr u16 kWaveFormatPcm = 1;
constexpr u16 kWaveFormatExtensible = 0xFFFE;
constexpr size_t kFmtFormatTag = 0;
constexpr size_t kFmtChannels = 2;
constexpr size_t kFmtSampleRate = 4;
constexpr size_t kFmtBitsPerSample = 14;
constexpr size_t kFmtMinimumBytes = 16;
constexpr size_t kFmtSubFormatOffset = 24;  // EXTENSIBLE: the sub-format GUID, whose first u16 is the format tag
constexpr size_t kFmtExtensibleBytes = 40;
constexpr u16 kPcmBits = 16;

}  // namespace

std::optional<WaveLayout> parseWaveLayout(std::span<const u8> file) {
    if (file.size() < kResourceHeaderBytes + kRiffHeaderBytes) return std::nullopt;
    const u8* riff = file.data() + kResourceHeaderBytes;
    const size_t riffSize = file.size() - kResourceHeaderBytes;
    if (std::memcmp(riff, "RIFF", 4) != 0 || std::memcmp(riff + 8, "WAVE", 4) != 0) return std::nullopt;

    WaveLayout layout;
    bool haveFormat = false;
    size_t position = kRiffHeaderBytes;
    while (position + kChunkHeaderBytes <= riffSize) {
        const u8* chunk = riff + position;
        const u32 size = Gear::readU32(chunk + 4);
        const u8* body = chunk + kChunkHeaderBytes;
        const size_t bodyOffset = position + kChunkHeaderBytes;

        if (std::memcmp(chunk, "fmt ", 4) == 0) {
            if (size < kFmtMinimumBytes || bodyOffset + size > riffSize) return std::nullopt;
            u16 tag = Gear::readU16(body + kFmtFormatTag);
            if (tag == kWaveFormatExtensible) {
                if (size < kFmtExtensibleBytes) return std::nullopt;
                tag = Gear::readU16(body + kFmtSubFormatOffset);
            }

            if (tag != kWaveFormatPcm || Gear::readU16(body + kFmtBitsPerSample) != kPcmBits) return std::nullopt;
            layout.format.channels = Gear::readU16(body + kFmtChannels);
            layout.format.sampleRate = Gear::readU32(body + kFmtSampleRate);
            haveFormat = true;
        } else if (std::memcmp(chunk, "data", 4) == 0) {
            if (!haveFormat || bodyOffset + size > riffSize || layout.format.channels == 0) return std::nullopt;
            if (size % (layout.format.channels * 2) != 0) return std::nullopt;
            layout.pcmOffset = kResourceHeaderBytes + bodyOffset;
            layout.pcmSize = size;
            return layout;
        }

        position = bodyOffset + size + (size & 1);
    }

    return std::nullopt;
}

}  // namespace Host::DataPack
