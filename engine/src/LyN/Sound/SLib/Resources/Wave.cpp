#include "Sound/SLib/Resources/Wave.h"

#include <cstring>
#include <fstream>

#include "Gear/Bytes.h"
#include "Gear/Logging/Log.h"

// Wave: the .son header parser, the SoundHeaders.bin loader and the .smp multi-player, .sva switch-variable and .snk
// bank parsers (each one reads a resource, checks its tag and returns plain data).
// Was: Wave.cpp (parseWaveHeader, SoundHeaders), Smp.cpp (parseMultiPlayer, parseSwitchVariables, parseBank).
// Specified in docs/formats/sound.md.

namespace LyN::Sound {

namespace {

// The 0x20-byte resource header of a .son, and the RIFF file behind it.
constexpr size_t kResourceHeader = 0x20;
constexpr size_t kResourceTagOffset = 0x14;  // the "SON" tag inside the resource header
constexpr size_t kRiffHeaderSize = 12;       // "RIFF", the file size, "WAVE"
constexpr size_t kWaveTagOffset = 8;         // "WAVE" inside the RIFF header
// u32, so that the offset step is computed in 32 bits as before
constexpr u32 kChunkHeaderSize = 8;  // a chunk's id and size
constexpr size_t kChunkSizeOffset = 4;

// "fmt " chunk: WAVEFORMAT fields by byte offset from the chunk's body.
constexpr u32 kFmtBaseSize = 16;  // formatTag .. bitsPerSample
constexpr u32 kFmtExtensibleSize = 24;
constexpr size_t kFmtChannelsOffset = 2;
constexpr size_t kFmtSampleRateOffset = 4;
constexpr size_t kFmtBlockAlignOffset = 12;
constexpr size_t kFmtBitsPerSampleOffset = 14;
constexpr size_t kFmtChannelMaskOffset = 20;  // EXTENSIBLE only

constexpr u32 kFactSize = 4;  // "fact": the frame count

// "LySE" chunk: the export settings; the third u32 is kept.
constexpr u32 kLyseSize = 12;
constexpr size_t kLyseValueOffset = 8;

// "cue " chunk: a u32 count, then 24-byte cue points (id, position, ..., sample offset).
constexpr u32 kCueCountSize = 4;
constexpr size_t kCueEntrySize = 24;
constexpr size_t kCuePositionOffset = 4;
constexpr size_t kCueSampleOffsetOffset = 20;

// SoundHeaders.bin: u32 count, then per .son { u32 key; u32 size; header }.
constexpr size_t kHeadersCountSize = 4;
constexpr size_t kHeadersSizeOffset = 4;  // the size, after the key
constexpr size_t kHeadersEntryPrefix = 8;

// Switch variables (.sva): the highest file version, the first unsupported variable version, the variable version
// that carries one more u32, and the length of a name slot.
constexpr u32 kSwitchFileLatestVersion = 1;
constexpr u32 kSwitchVariableVersionLimit = 4;
constexpr u32 kSwitchVariableExtraWordVersion = 2;
constexpr size_t kSwitchNameBytes = 0x40;

}  // namespace

std::optional<WaveFormat> parseWaveHeader(std::span<const u8> file) {
    if (file.size() < kResourceHeader + kRiffHeaderSize) return std::nullopt;
    if (std::memcmp(file.data() + kResourceTagOffset, "SON", 4) != 0) return std::nullopt;

    const u8* wave = file.data() + kResourceHeader;
    const size_t size = file.size() - kResourceHeader;
    if (std::memcmp(wave, "RIFF", 4) != 0 || std::memcmp(wave + kWaveTagOffset, "WAVE", 4) != 0) return std::nullopt;

    WaveFormat format;
    size_t offset = kRiffHeaderSize;

    while (offset + kChunkHeaderSize <= size) {
        const u8* chunkId = wave + offset;
        const u32 chunkSize = Gear::readU32(wave + offset + kChunkSizeOffset);
        const u8* body = wave + offset + kChunkHeaderSize;
        const size_t available = size - (offset + kChunkHeaderSize);

        if (std::memcmp(chunkId, "data", 4) == 0) {
            format.dataOffset = u32(kResourceHeader + offset + kChunkHeaderSize);
            format.dataSize = chunkSize;

            return format.channels ? std::optional<WaveFormat>(format) : std::nullopt;
        }

        if (chunkSize > available) break;

        if (std::memcmp(chunkId, "fmt ", 4) == 0 && chunkSize >= kFmtBaseSize) {
            format.formatTag = Gear::readU16(body);
            format.channels = Gear::readU16(body + kFmtChannelsOffset);
            format.sampleRate = Gear::readU32(body + kFmtSampleRateOffset);
            format.blockAlign = Gear::readU16(body + kFmtBlockAlignOffset);
            format.bitsPerSample = Gear::readU16(body + kFmtBitsPerSampleOffset);
            if (format.formatTag == WaveFormat::kFormatExtensible && chunkSize >= kFmtExtensibleSize)
                format.channelMask = Gear::readU32(body + kFmtChannelMaskOffset);
        } else if (std::memcmp(chunkId, "fact", 4) == 0 && chunkSize >= kFactSize) {
            format.frameCount = Gear::readU32(body);
        } else if (std::memcmp(chunkId, "LySE", 4) == 0 && chunkSize >= kLyseSize) {
            format.lyseValue = Gear::readU32(body + kLyseValueOffset);
        } else if (std::memcmp(chunkId, "cue ", 4) == 0 && chunkSize >= kCueCountSize) {
            const u32 cueCount = Gear::readU32(body);
            for (u32 i = 0; i < cueCount && kCueCountSize + size_t(i + 1) * kCueEntrySize <= chunkSize; i++) {
                const u8* cue = body + kCueCountSize + size_t(i) * kCueEntrySize;
                format.cues.push_back({Gear::readU32(cue), Gear::readU32(cue + kCuePositionOffset),
                                       Gear::readU32(cue + kCueSampleOffsetOffset)});
            }
        }

        // chunks are padded to an even size
        offset += kChunkHeaderSize + chunkSize + (chunkSize & 1);
    }

    return std::nullopt;
}

bool SoundHeaders::load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;

    std::vector<u8> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.size() < kHeadersCountSize) return false;

    const u32 count = Gear::readU32(bytes.data());
    size_t offset = kHeadersCountSize;

    for (u32 i = 0; i < count; i++) {
        if (offset + kHeadersEntryPrefix > bytes.size()) return false;

        const u32 key = Gear::readU32(&bytes[offset]);
        const u32 size = Gear::readU32(&bytes[offset + kHeadersSizeOffset]);
        offset += kHeadersEntryPrefix;
        if (offset + size > bytes.size()) return false;

        if (auto format = parseWaveHeader({&bytes[offset], size})) formats_.emplace(key, std::move(*format));
        offset += size;
    }

    return true;
}

const WaveFormat* SoundHeaders::find(u32 key) const {
    auto entry = formats_.find(key);

    return entry == formats_.end() ? nullptr : &entry->second;
}

MultiPlayer parseMultiPlayer(const LyN::Resource::Resource& resource) {
    resource.expectTag("SMP_");
    LyN::Resource::Reader reader(resource.data());

    MultiPlayer player;
    player.version = reader.readU32();
    player.fileCount = reader.readU32();
    if (player.version >= 1) player.flags = reader.readU16();

    if (player.version >= 2) {
        player.mode = reader.readU32();

        if (player.mode == MultiPlayer::kRandom) {
            for (u32 i = 0; i < player.fileCount; i++) player.chances.push_back(reader.readU16());
            if (player.version > 2) player.history = reader.readU8();
        } else if (player.mode == MultiPlayer::kSwitch) {
            player.variable = reader.readU16();
            if (player.version > 5) player.follow = reader.readU32();
            for (u32 i = 0; i < player.fileCount; i++) player.switchValues.push_back(reader.readU8());
        }
    }

    for (const LyN::Resource::Ref& ref : resource.refs()) {
        if (ref.flags == 1) player.children.push_back({ref.key, ref.role});
    }

    return player;
}

int MultiPlayer::switchChild(u8 value) const {
    for (size_t i = 0; i < switchValues.size() && i < fileCount; i++) {
        if (switchValues[i] == value) return int(i);
    }

    return -1;
}

Bank parseBank(const LyN::Resource::Resource& resource) {
    resource.expectTag("SNK_");

    Bank bank;
    for (const LyN::Resource::Ref& ref : resource.refs()) {
        if (ref.resolvedByLoader()) bank.items.push_back({ref.key, ref.role});
    }

    return bank;
}

SwitchVariables parseSwitchVariables(const LyN::Resource::Resource& resource) {
    resource.expectTag("SVA_");
    LyN::Resource::Reader reader(resource.data());

    const u32 version = reader.readU32();
    if (version > kSwitchFileLatestVersion)
        throw Gear::LoadError(Gear::format("switch variables version %u not supported", version));

    auto name = [&] {
        const char* text = reinterpret_cast<const char*>(reader.take(kSwitchNameBytes));
        return std::string(text, strnlen(text, kSwitchNameBytes));
    };

    SwitchVariables variables;
    const u16 count = reader.readU16();

    for (u16 i = 0; i < count; i++) {
        const u32 variableVersion = reader.readU32();
        if (variableVersion >= kSwitchVariableVersionLimit)
            throw Gear::LoadError(Gear::format("switch variable version %u not supported", variableVersion));

        SwitchVariables::Variable variable;
        variable.id = reader.readU16();
        variable.global = reader.readU32() != 0;  // 0x5CADB0 tests the whole word

        const u8 valueCount = reader.readU8();
        variable.name = name();
        reader.skip(4);  // the u32 after the name

        for (u8 k = 0; k < valueCount; k++) {
            variable.values.push_back(reader.readU8());
            variable.valueNames.push_back(name());
        }

        if (variableVersion == kSwitchVariableExtraWordVersion) reader.skip(4);

        variables.variables.push_back(std::move(variable));
    }

    return variables;
}

const SwitchVariables::Variable* SwitchVariables::find(u32 id) const {
    for (const Variable& variable : variables) {
        if (variable.id == id) return &variable;
    }

    return nullptr;
}

}  // namespace LyN::Sound
