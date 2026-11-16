#include "Sound/SLib/Resources/Smx.h"

#include <cstring>
#include <bit>

#include "Gear/Bytes.h"

namespace LyN::Sound {

namespace {

// Aux preset factory 0x5EBE20, type 1 loader 0x5F9490 and type 0 loader 0x5F8500.
// Both use an inner u32-tag stream ending at -1. The shipped room presets use these versions.
bool readAuxPreset(LyN::Resource::Reader& r, u32 type, SceneMix::ReverbPreset* reverb) {
    while (r.remaining() >= 4) {
        const u32 tag = r.readU32();
        if (tag == 0xFFFFFFFF) return true;
        const u32 version = r.readU32();
        if (type == 1) {
            switch (tag) {
                case 0xEA52:
                    break;  // 0x5F7790: version only in the shipped presets
                case 0xEA54:
                    r.skip(size_t(10 + (version != 0)) * 4);
                    break;  // 0x5F8B30
                case 0xEA55:  // 0x5F8C30, version 3 reads the native parameter block
                    if (version != 3) return false;
                    for (u32& word : reverb->words) word = r.readU32();
                    reverb->defined = true;
                    reverb->type = 1;

                    break;
                case 0xEA56:  // 0x5F8930, version 2 discards 19 words
                    if (version != 2) return false;
                    r.skip(19 * 4);
                    break;
                case 0xEA57:  // 0x5F9490 -> 0x5ED230: i_Vol replaces parameter word 0
                    reverb->words[0] = version;
                    break;
                default:
                    return false;
            }
        } else if (type == 0) {
            // The echo (class 0x5EC5B0). The factory's vt+0x20 (0x5EC750) gave it level 0, a delay of
            // 0.1 s and a feedback of 0.5; the parameter block (+0xC0: level mB, delay s, feedback)
            // is set by EA55 (the level alone, vt+0x1C 0x5EC770) and EA57 (0x5F8410: a leading word,
            // then all three)
            if (!reverb->defined || reverb->type != 0) {
                reverb->defined = true;
                reverb->type = 0;
                reverb->words = {};
                reverb->words[1] = std::bit_cast<u32>(0.1f);
                reverb->words[2] = std::bit_cast<u32>(0.5f);
            }

            switch (tag) {
                case 0xEA52:
                    break;
                case 0xEA54:
                    r.skip(size_t(4 + (version != 0)) * 4);
                    break;  // 0x5F8370
                case 0xEA55:
                    reverb->words[0] = version;
                    break;              // the word after the tag is the level
                case 0xEA56:  // 0x5F8260: version 0's fixed effect data
                    if (version != 0) return false;
                    r.skip(39 * 4);
                    break;
                case 0xEA57:  // 0x5F8410
                    for (size_t i = 0; i < 3; i++) reverb->words[i] = r.readU32();
                    break;
                default:
                    return false;
            }
        } else {
            return false;
        }
    }

    return false;
}

// Name slots are indexed by group id, not by definition index.
void setName(SceneMix& mix, u32 id, std::string name) {
    for (SceneMix::Group& g : mix.groups) {
        if (g.defined && g.id == id) g.name = name;
    }
}

// The group names (tag 10: u_GroupNb, u_Size, then that many fixed-size names). Tags such as
// 3 (aux effect presets) have class-specific payloads the walk doesn't size, so when the walk
// stops early the name table is found by its header instead. Names are only for logs.
void readNames(std::span<const u8> data, size_t from, SceneMix& mix) {
    for (size_t p = from; p + 12 <= data.size(); p += 4) {
        if (Gear::readU32(&data[p]) != 10) continue;
        const u32 count = Gear::readU32(&data[p + 4]);
        const u32 size = Gear::readU32(&data[p + 8]);
        if (count == 0 || count > 256 || size == 0 || size > 0x400 || p + 12 + size_t(count) * size > data.size())
            continue;
        for (u32 i = 0; i < count; i++) {
            const char* s = reinterpret_cast<const char*>(&data[p + 12 + size_t(i) * size]);
            setName(mix, i, std::string(s, strnlen(s, size)));
        }

        return;
    }
}

// An aux send (0x5F6EA0): u32 version, u32 flags, i32 level, [version < 2] u32, curve key,
// [version < 2] u32.
SceneMix::Group::AuxSend readAuxSend(LyN::Resource::Reader& r, const LyN::Resource::Resource& resource) {
    SceneMix::Group::AuxSend send;
    send.present = true;
    const u32 version = r.readU32();
    send.flags = r.readU32();
    if (version == 0) send.flags = u32(send.flags & 2 ? 1 : 0) | u32(send.flags & 0x20 ? 2 : 0);
    send.level = Millibel(r.readU32());
    if (version < 2) r.skip(4);
    const size_t curveAt = r.pos();
    send.curveKey = resource.keyAt(curveAt, r.readU32());
    if (version < 2) r.skip(4);

    return send;
}

// A group definition (0x5F7000). False when an insert's payload can't be sized.
bool readGroup(LyN::Resource::Reader& r, const LyN::Resource::Resource& resource, SceneMix::Group& g) {
    const u32 version = r.readU32();
    g.defined = true;
    g.id = r.readU32();
    g.output = r.readU32();
    g.level = Millibel(r.readU32());
    const u32 inserts = r.readU32();  // mi_InsertCount
    for (u32 i = 0; i < inserts; i++) {
        SceneMix::GroupInsert in;
        in.type = r.readU32();
        auto words = [&](u32 n) {
            for (u32 k = 0; k < n; k++) in.data.push_back(r.readU32());
        };

        switch (in.type) {  // factory 0x5F24D0; an unknown type creates nothing and reads nothing
            case 0:  // 0x5FE6E0
                in.version = r.readU32();
                if (in.version) words(6);
                break;
            case 1:  // 0x5FE650: the value is read either way; version 0 resets it to 5000
                in.version = r.readU32();
                words(1);
                if (!in.version) in.data[0] = 5000;
                break;
            case 2:  // 0x5FE520
                in.version = r.readU32();
                if (in.version) words(4);
                break;
            case 3:  // 0x5FE870: version 0 loads a nested object of its own class
                in.version = r.readU32();
                if (!in.version) return false;
                break;
            default:
                continue;
        }

        g.inserts.push_back(std::move(in));
    }

    for (int aux = 0; aux < 4; aux++) {
        if (r.readU32() != 0) g.auxSends[aux] = readAuxSend(r, resource);
    }

    if (version != 0) g.flags = r.readU32();
    return true;
}

}  // namespace

SceneMix parseSceneMix(const LyN::Resource::Resource& resource) {
    resource.expectTag("SMX_");
    LyN::Resource::Reader r(resource.data());
    SceneMix mix;
    const u16 count = r.readU16();

    mix.version = r.readU16();
    mix.groups.resize(count);
    if (mix.version >= 0x100C) throw Gear::LoadError(Gear::format("scene mix version %#x not supported", mix.version));
    auto group = [&](u32 index) -> SceneMix::Group& {
        if (index >= mix.groups.size()) throw Gear::LoadError(Gear::format("scene mix group %u out of range", index));
        return mix.groups[index];
    };
    auto key = [&] {  // curve references go through the reference table (0x5E62B0)
        const size_t at = r.pos();
        return resource.keyAt(at, r.readU32());
    };

    bool walking = true;
    while (walking && r.remaining() >= 4) {
        const u32 tag = r.readU32();
        switch (tag) {
            case 3: {  // aux effect slot, type, then its class's inner tag stream
                const u32 slot = r.readU32(), type = r.readU32();
                if (slot < mix.auxTypes.size()) mix.auxTypes[slot] = type + 1;
                SceneMix::ReverbPreset ignored;
                SceneMix::ReverbPreset& preset = slot < mix.reverb.size() ? mix.reverb[slot] : ignored;
                if (type == 3) {
                    // Class 3 (0x5F7840, vtable 0xC8DA3C): no effect. Its Load (vt+4, 0x5F7880) reads nothing and
                    // returns 1, and the factory 0x5EBE20 gives it the type 3 that 0x5D8E70 turns into no platform
                    // effect, so its aux voice is silent (0x5D86A0 mutes a voice without an effect). The project mix
                    // gives all four slots this one (the walk goes on with the next tag), and a slot falls back to
                    // it when no snapshot has a preset (0x5DDF90)
                    preset = {};
                    preset.defined = true;
                    preset.type = 3;

                    break;
                }

                if (!readAuxPreset(r, type, &preset)) walking = false;
                break;
            }
            case 0: {  // old group definition
                SceneMix::Group& g = group(r.readU32());
                g.defined = true;
                g.id = r.readU32();
                g.output = r.readU32();
                g.level = Millibel(r.readU32());
                r.skip(4);  // mi_InsertCount (reset to 0)

                break;
            }
            case 1: {  // an aux send of a group: group index, slot, then the send
                const u32 index = r.readU32(), slot = r.readU32();
                SceneMix::Group::AuxSend send;
                if (mix.version < 0x1001) {
                    send.present = true;
                    send.flags = r.readU32();
                    send.level = Millibel(r.readU32());
                } else
                    send = readAuxSend(r, resource);
                if (slot < 4) group(index).auxSends[slot] = send;

                break;
            }
            case 4:
                mix.fadeInCurve = key();
                if (mix.version > 0x1001) mix.inTime = r.readF32();
                break;
            case 5:
                mix.fadeOutCurve = key();
                if (mix.version > 0x1001) mix.outTime = r.readF32();
                break;
            case 6:
                mix.priority = r.readU32();
                break;
            case 7:
                mix.blendCurve = key();

                break;
            case 8:  // group definition
                if (!readGroup(r, resource, group(r.readU32()))) walking = false;
                break;
            case 9:
                mix.time = r.readF32();
                break;
            case 10: {  // group names
                const u32 n = r.readU32();
                const u32 size = r.readU32();
                for (u32 i = 0; i < n; i++) {
                    const char* s = reinterpret_cast<const char*>(r.take(size));
                    setName(mix, i, std::string(s, strnlen(s, size)));
                }

                break;
            }
            case 11:
                r.skip(size_t(r.readU32()) * 4);
                break;
            case 12:
                mix.flags = r.readU16() & 0x3F9C;
                break;
            case 13:
                mix.nearFar = true;
                mix.near = r.readF32();
                mix.far = r.readF32();
                break;
            case 14:  // the keys go through the reference table (0x5E62B0)
                mix.excludedFiles = r.readU32();

                for (u32 i = 0; i < mix.excludedFiles; i++) mix.excludedKeys.push_back(key());
                break;
            case 15:
            case 16:
                r.skip(4);
                break;  // i32_Trash, b_Trash
            case 17: {  // mu_MixFileCount: all the keys, then all the levels (0x5EA460 loads both arrays in step)
                mix.mixFiles = r.readU32();
                for (u32 i = 0; i < mix.mixFiles; i++) {
                    SceneMix::MixFile file;
                    file.key = key();
                    file.level = Millibel(r.readU32());
                    mix.mixFileLevels.push_back(file);
                }

                break;
            }
            case 18:
                mix.overriding = r.readU32();
                break;
            case 19: {  // 0x5EABC0 makes the object, 0x5F7250 loads it: a version (anything but 0 reads no more)
                mix.paramVolume.present = true;
                if (r.readU32() != 0) break;
                SceneMix::ParamVolume& pv = mix.paramVolume;
                pv.mode = r.readU32();
                pv.mute = r.readU32();
                pv.source = r.readU32();
                pv.smooth = r.readF32();
                pv.rate = r.readF32();    // +0x14 is read before +0x10
                pv.target = r.readF32();
                pv.curveKey = key();

                break;
            }
            case 20:
                mix.autoDucking = r.readU32();
                break;
            case 0xFFFFFFFF:
                mix.complete = true;

                // 0x5EA460's end: older versions are exempt from the world's pause, and before 0x100B a flag
                // bit 0x40 is set
                if (mix.version < 0x1003) mix.flags |= 0x18;
                if (mix.version < 0x100B) mix.flags |= 0x40;

                return mix;
            default:  // an unknown tag reads nothing and the next word is taken as the next tag
                break;
        }
    }

    readNames(resource.data(), r.pos(), mix);
    return mix;
}

f32 SceneMix::ReverbPreset::echoDelay() const { return std::bit_cast<f32>(words[1]); }
f32 SceneMix::ReverbPreset::echoFeedback() const { return std::bit_cast<f32>(words[2]); }
f32 SceneMix::ReverbPreset::roomFilterFreq() const { return std::bit_cast<f32>(words[5]); }
f32 SceneMix::ReverbPreset::roomFilterMain() const { return std::bit_cast<f32>(words[6]); }
f32 SceneMix::ReverbPreset::roomFilterHF() const { return std::bit_cast<f32>(words[7]); }
f32 SceneMix::ReverbPreset::reflectionsGain() const { return std::bit_cast<f32>(words[8]); }
f32 SceneMix::ReverbPreset::reverbGain() const { return std::bit_cast<f32>(words[9]); }
f32 SceneMix::ReverbPreset::decayTime() const { return std::bit_cast<f32>(words[10]); }
f32 SceneMix::ReverbPreset::density() const { return std::bit_cast<f32>(words[11]); }
f32 SceneMix::ReverbPreset::roomSize() const { return std::bit_cast<f32>(words[12]); }

const SceneMix::Group* SceneMix::find(u32 id) const {
    for (const Group& g : groups) {
        if (g.defined && g.id == id) return &g;
    }

    return nullptr;
}

Millibel SceneMix::chainLevel(u32 id) const {
    i64 sum = 0;
    for (int depth = 0; depth < 16; depth++) {  // the tree is shallow; guards against cycles
        const Group* g = find(id);
        if (!g) break;
        sum += g->level;
        if (g->output >= 0x80000000u || g->output == g->id) break;
        id = g->output;
    }

    return clampMb(sum);
}

}  // namespace LyN::Sound
