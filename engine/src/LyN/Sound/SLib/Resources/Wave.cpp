#include "Sound/SLib/Resources/Wave.h"

#include <cstring>
#include <fstream>

#include "Gear/Bytes.h"
#include "Gear/Logging/Log.h"

namespace LyN::Sound {

namespace {
constexpr size_t kResourceHeader = 0x20;
}

std::optional<WaveFormat> parseWaveHeader(std::span<const u8> file) {
    if (file.size() < kResourceHeader + 12) return std::nullopt;
    if (std::memcmp(file.data() + 0x14, "SON", 4) != 0) return std::nullopt;
    const u8* w = file.data() + kResourceHeader;
    const size_t size = file.size() - kResourceHeader;
    if (std::memcmp(w, "RIFF", 4) != 0 || std::memcmp(w + 8, "WAVE", 4) != 0) return std::nullopt;

    WaveFormat f;
    size_t p = 12;
    while (p + 8 <= size) {
        const u8* id = w + p;
        const u32 chunkSize = Gear::readU32(w + p + 4);
        const u8* body = w + p + 8;
        const size_t avail = size - (p + 8);

        if (std::memcmp(id, "data", 4) == 0) {
            f.dataOffset = u32(kResourceHeader + p + 8);
            f.dataSize = chunkSize;
            return f.channels ? std::optional<WaveFormat>(f) : std::nullopt;
        }

        if (chunkSize > avail) break;
        if (std::memcmp(id, "fmt ", 4) == 0 && chunkSize >= 16) {
            f.formatTag = Gear::readU16(body);
            f.channels = Gear::readU16(body + 2);
            f.sampleRate = Gear::readU32(body + 4);
            f.blockAlign = Gear::readU16(body + 12);
            f.bitsPerSample = Gear::readU16(body + 14);
            if (f.formatTag == 0xFFFE && chunkSize >= 24) f.channelMask = Gear::readU32(body + 20);
        } else if (std::memcmp(id, "fact", 4) == 0 && chunkSize >= 4) {
            f.frameCount = Gear::readU32(body);
        } else if (std::memcmp(id, "LySE", 4) == 0 && chunkSize >= 12) {
            f.lyseValue = Gear::readU32(body + 8);
        } else if (std::memcmp(id, "cue ", 4) == 0 && chunkSize >= 4) {
            const u32 n = Gear::readU32(body);
            for (u32 i = 0; i < n && 4 + size_t(i + 1) * 24 <= chunkSize; i++) {
                const u8* c = body + 4 + size_t(i) * 24;
                f.cues.push_back({Gear::readU32(c), Gear::readU32(c + 4), Gear::readU32(c + 20)});
            }
        }

        p += 8 + chunkSize + (chunkSize & 1);
    }

    return std::nullopt;
}

bool SoundHeaders::load(const std::filesystem::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::vector<u8> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (bytes.size() < 4) return false;
    const u32 count = Gear::readU32(bytes.data());
    size_t p = 4;
    for (u32 i = 0; i < count; i++) {
        if (p + 8 > bytes.size()) return false;
        const u32 key = Gear::readU32(&bytes[p]);
        const u32 size = Gear::readU32(&bytes[p + 4]);
        p += 8;
        if (p + size > bytes.size()) return false;
        if (auto f = parseWaveHeader({&bytes[p], size})) formats_.emplace(key, std::move(*f));
        p += size;
    }

    return true;
}

const WaveFormat* SoundHeaders::find(u32 key) const {
    auto it = formats_.find(key);
    return it == formats_.end() ? nullptr : &it->second;
}

}  // namespace LyN::Sound
