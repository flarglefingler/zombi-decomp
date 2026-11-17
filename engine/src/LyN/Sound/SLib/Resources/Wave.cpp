#include "Sound/SLib/Resources/Wave.h"

#include <cstring>
#include <fstream>

#include "Gear/Bytes.h"
#include "Gear/Logging/Log.h"

// Wave (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   Wave.cpp                           (no class of its own)
//   Smp.cpp                            (no class of its own)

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

MultiPlayer parseMultiPlayer(const LyN::Resource::Resource& resource) {
    resource.expectTag("SMP_");
    LyN::Resource::Reader r(resource.data());
    MultiPlayer m;
    m.version = r.readU32();
    m.fileCount = r.readU32();
    if (m.version >= 1) m.flags = r.readU16();
    if (m.version >= 2) {
        m.mode = r.readU32();
        if (m.mode == MultiPlayer::kRandom) {
            for (u32 i = 0; i < m.fileCount; i++) m.chances.push_back(r.readU16());
            if (m.version > 2) m.history = r.readU8();
        } else if (m.mode == MultiPlayer::kSwitch) {
            m.variable = r.readU16();
            if (m.version > 5) m.follow = r.readU32();
            for (u32 i = 0; i < m.fileCount; i++) m.switchValues.push_back(r.readU8());
        }
    }

    for (const LyN::Resource::Ref& ref : resource.refs()) {
        if (ref.flags == 1) m.children.push_back({ref.key, ref.role});
    }

    return m;
}

int MultiPlayer::switchChild(u8 value) const {
    for (size_t i = 0; i < switchValues.size() && i < fileCount; i++) {
        if (switchValues[i] == value) return int(i);
    }

    return -1;
}

Bank parseBank(const LyN::Resource::Resource& resource) {
    resource.expectTag("SNK_");
    Bank b;
    for (const LyN::Resource::Ref& ref : resource.refs()) {
        if (ref.resolvedByLoader()) b.items.push_back({ref.key, ref.role});
    }

    return b;
}

SwitchVariables parseSwitchVariables(const LyN::Resource::Resource& resource) {
    resource.expectTag("SVA_");
    LyN::Resource::Reader r(resource.data());
    const u32 version = r.readU32();
    if (version > 1) throw Gear::LoadError(Gear::format("switch variables version %u not supported", version));
    auto name = [&] {
        const char* s = reinterpret_cast<const char*>(r.take(0x40));
        return std::string(s, strnlen(s, 0x40));
    };

    SwitchVariables vars;
    const u16 count = r.readU16();
    for (u16 i = 0; i < count; i++) {
        const u32 v = r.readU32();
        if (v >= 4) throw Gear::LoadError(Gear::format("switch variable version %u not supported", v));
        SwitchVariables::Variable var;
        var.id = r.readU16();
        var.global = r.readU32() != 0;  // 0x5CADB0 tests the whole word
        const u8 n = r.readU8();
        var.name = name();
        r.skip(4);
        for (u8 k = 0; k < n; k++) {
            var.values.push_back(r.readU8());
            var.valueNames.push_back(name());
        }

        if (v == 2) r.skip(4);
        vars.variables.push_back(std::move(var));
    }

    return vars;
}

const SwitchVariables::Variable* SwitchVariables::find(u32 id) const {
    for (const Variable& v : variables) {
        if (v.id == id) return &v;
    }

    return nullptr;
}

}  // namespace LyN::Sound
