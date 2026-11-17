#include "Sound/SLib/Resources/Smx.h"

#include <bit>
#include <cstring>

#include "Gear/Bytes.h"

// The .smx scene-mix parser (loader 0x5EA460): walks the resource's u32 tags into a SceneMix. Specified in
// docs/formats/sound.md.

namespace LyN::Sound {

namespace {

// Tags of the resource's walk (0x5EA460). Tags 15 and 16 are read and dropped (i32_Trash, b_Trash).
constexpr u32 kTagOldGroup = 0;           // a group definition of the first format
constexpr u32 kTagAuxSend = 1;            // an aux send of a group
constexpr u32 kTagAuxEffect = 3;          // an aux slot's effect, with its class's inner tag stream
constexpr u32 kTagFadeInCurve = 4;
constexpr u32 kTagFadeOutCurve = 5;
constexpr u32 kTagPriority = 6;
constexpr u32 kTagBlendCurve = 7;
constexpr u32 kTagGroup = 8;              // a group definition
constexpr u32 kTagTime = 9;
constexpr u32 kTagGroupNames = 10;
constexpr u32 kTagSkippedWords = 11;      // [I] a count, then that many u32 skipped
constexpr u32 kTagFlags = 12;
constexpr u32 kTagNearFar = 13;
constexpr u32 kTagExcludedFiles = 14;
constexpr u32 kTagTrashInt = 15;
constexpr u32 kTagTrashBool = 16;
constexpr u32 kTagMixFiles = 17;
constexpr u32 kTagOverriding = 18;
constexpr u32 kTagParamVolume = 19;
constexpr u32 kTagAutoDucking = 20;
constexpr u32 kTagEnd = 0xFFFFFFFF;       // ends the walk (and an effect's inner stream)

// The resource versions at which the walk changes (0x5EA460).
constexpr u16 kVersionFirstUnsupported = 0x100C;
// before it an aux send is flags and level only; fade times come after it
constexpr u16 kVersionAuxSendWithCurve = 0x1001;
constexpr u16 kVersionPauseExempt = 0x1003;  // older versions are exempt from the world's pause
constexpr u16 kVersionFlag40 = 0x100B;       // older versions get flag bit 0x40

// A snapshot's flag word: the bits tag 12 keeps, and the bits the end tag sets for older versions.
constexpr u16 kSnapshotFlagsMask = 0x3F9C;
constexpr u16 kFlagsPauseExempt = 0x18;
constexpr u16 kFlagBit40 = 0x40;

// An aux slot's effect class (the type tag 3 carries, factory 0x5EBE20).
constexpr u32 kEffectEcho = 0;
constexpr u32 kEffectRoomReverb = 1;
constexpr u32 kEffectNone = 3;  // class 0x5F7840: no platform effect, a silent aux voice

// The tags of an effect's inner stream (u32 tag, u32 version, payload; the same tags carry other payloads in the
// room reverb and in the echo). [I] the names say what the payload is, the tag numbers are the resource's.
constexpr u32 kEffectTagHeader = 0xEA52;       // a version only in the shipped presets
constexpr u32 kEffectTagLegacyBlock = 0xEA54;  // a block of unused words
constexpr u32 kEffectTagParameters = 0xEA55;   // the parameter block (room) or the level (echo)
constexpr u32 kEffectTagFixedData = 0xEA56;    // fixed effect data, discarded
constexpr u32 kEffectTagVolume = 0xEA57;       // the volume (room) or all three parameters (echo)

// Sizes, in u32 words, of the payloads the walk skips.
constexpr size_t kWordBytes = 4;
constexpr int kRoomLegacyBlockWords = 10;  // +1 when the version is not 0
constexpr int kRoomFixedDataWords = 19;    // version 2
constexpr int kEchoLegacyBlockWords = 4;   // +1 when the version is not 0
constexpr int kEchoFixedDataWords = 39;    // version 0
constexpr u32 kEchoParameterCount = 3;     // level, delay, feedback

// The room reverb's parameter block is version 3 of tag EA55; the fixed data is version 2 of EA56 (room) and
// version 0 (echo).
constexpr u32 kRoomParametersVersion = 3;
constexpr u32 kRoomFixedDataVersion = 2;
constexpr u32 kEchoFixedDataVersion = 0;

// The echo's defaults (the factory's vt+0x20, 0x5EC750): level 0, a delay of 0.1 s, a feedback of 0.5.
constexpr f32 kEchoDefaultDelay = 0.1f;
constexpr f32 kEchoDefaultFeedback = 0.5f;

// Group names (tag 10): the sizes that make a name table plausible when it is searched for by its header.
constexpr size_t kNameTableHeaderBytes = 12;  // tag, count, size
constexpr u32 kNameTableMaxCount = 256;
constexpr u32 kNameTableMaxSize = 0x400;

// An aux send of version 0 (0x5F6EA0): two of its flag bits become the bits of the current format.
constexpr u32 kLegacySendFlagToBit0 = 0x2;   // [I] becomes flag bit 0
constexpr u32 kLegacySendFlagToBit1 = 0x20;  // [I] becomes flag bit 1

// A group's inserts (factory 0x5F24D0): the type ids, and what a type's payload holds.
constexpr u32 kInsertSixFloats = 0;           // 0x5FE6E0
constexpr u32 kInsertOneValue = 1;            // 0x5FE650
constexpr u32 kInsertFourWords = 2;           // 0x5FE520
constexpr u32 kInsertNested = 3;              // 0x5FE870
constexpr u32 kInsertSixFloatsCount = 6;
constexpr u32 kInsertFourWordsCount = 4;
constexpr u32 kInsertOneValueDefault = 5000;  // what version 0 resets the value to

// Level chains (chainLevel): how many parents are followed, and the output id that means the device.
constexpr int kMaxChainDepth = 16;
constexpr u32 kDeviceOutput = 0x80000000u;

// Aux preset factory 0x5EBE20, type 1 loader 0x5F9490 and type 0 loader 0x5F8500.
// Both use an inner u32-tag stream ending at -1. The shipped room presets use these versions.
bool readAuxPreset(LyN::Resource::Reader& reader, u32 type, SceneMix::ReverbPreset* reverb) {
    while (reader.remaining() >= 4) {
        const u32 tag = reader.readU32();
        if (tag == kTagEnd) return true;

        const u32 version = reader.readU32();

        if (type == kEffectRoomReverb) {
            switch (tag) {
                case kEffectTagHeader:
                    // 0x5F7790: version only in the shipped presets
                    break;

                case kEffectTagLegacyBlock:
                    // 0x5F8B30
                    reader.skip(size_t(kRoomLegacyBlockWords + (version != 0)) * kWordBytes);
                    break;

                case kEffectTagParameters:
                    // 0x5F8C30, version 3 reads the native parameter block
                    if (version != kRoomParametersVersion) return false;

                    for (u32& word : reverb->words) word = reader.readU32();
                    reverb->defined = true;
                    reverb->type = kEffectRoomReverb;

                    break;

                case kEffectTagFixedData:
                    // 0x5F8930, version 2 discards 19 words
                    if (version != kRoomFixedDataVersion) return false;

                    reader.skip(kRoomFixedDataWords * kWordBytes);
                    break;

                case kEffectTagVolume:
                    // 0x5F9490 -> 0x5ED230: i_Vol replaces parameter word 0
                    reverb->words[0] = version;
                    break;

                default:
                    return false;
            }
        } else if (type == kEffectEcho) {
            // The echo (class 0x5EC5B0). The factory's vt+0x20 (0x5EC750) gave it level 0, a delay of
            // 0.1 s and a feedback of 0.5; the parameter block (+0xC0: level mB, delay s, feedback)
            // is set by EA55 (the level alone, vt+0x1C 0x5EC770) and EA57 (0x5F8410: a leading word,
            // then all three)
            if (!reverb->defined || reverb->type != kEffectEcho) {
                reverb->defined = true;
                reverb->type = kEffectEcho;
                reverb->words = {};
                reverb->words[1] = std::bit_cast<u32>(kEchoDefaultDelay);
                reverb->words[2] = std::bit_cast<u32>(kEchoDefaultFeedback);
            }

            switch (tag) {
                case kEffectTagHeader:
                    break;

                case kEffectTagLegacyBlock:
                    // 0x5F8370
                    reader.skip(size_t(kEchoLegacyBlockWords + (version != 0)) * kWordBytes);
                    break;

                case kEffectTagParameters:
                    // the word after the tag is the level
                    reverb->words[0] = version;
                    break;

                case kEffectTagFixedData:
                    // 0x5F8260: version 0's fixed effect data
                    if (version != kEchoFixedDataVersion) return false;

                    reader.skip(kEchoFixedDataWords * kWordBytes);
                    break;

                case kEffectTagVolume:
                    // 0x5F8410
                    for (size_t i = 0; i < kEchoParameterCount; i++) reverb->words[i] = reader.readU32();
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
    for (SceneMix::Group& group : mix.groups) {
        if (group.defined && group.id == id) group.name = name;
    }
}

// The group names (tag 10: u_GroupNb, u_Size, then that many fixed-size names). Tags such as
// 3 (aux effect presets) have class-specific payloads the walk doesn't size, so when the walk
// stops early the name table is found by its header instead. Names are only for logs.
void readNames(std::span<const u8> data, size_t from, SceneMix& mix) {
    for (size_t offset = from; offset + kNameTableHeaderBytes <= data.size(); offset += 4) {
        if (Gear::readU32(&data[offset]) != kTagGroupNames) continue;

        const u32 count = Gear::readU32(&data[offset + 4]);
        const u32 size = Gear::readU32(&data[offset + 8]);
        if (count == 0 || count > kNameTableMaxCount || size == 0 || size > kNameTableMaxSize ||
            offset + kNameTableHeaderBytes + size_t(count) * size > data.size())
            continue;

        for (u32 i = 0; i < count; i++) {
            const char* text = reinterpret_cast<const char*>(&data[offset + kNameTableHeaderBytes + size_t(i) * size]);
            setName(mix, i, std::string(text, strnlen(text, size)));
        }

        return;
    }
}

// An aux send (0x5F6EA0): u32 version, u32 flags, i32 level, [version < 2] u32, curve key,
// [version < 2] u32.
SceneMix::Group::AuxSend readAuxSend(LyN::Resource::Reader& reader, const LyN::Resource::Resource& resource) {
    SceneMix::Group::AuxSend send;
    send.present = true;

    const u32 version = reader.readU32();
    send.flags = reader.readU32();
    if (version == 0)
        send.flags = u32(send.flags & kLegacySendFlagToBit0 ? 1 : 0) | u32(send.flags & kLegacySendFlagToBit1 ? 2 : 0);

    send.level = Millibel(reader.readU32());
    if (version < 2) reader.skip(4);

    const size_t curveAt = reader.pos();
    send.curveKey = resource.keyAt(curveAt, reader.readU32());
    if (version < 2) reader.skip(4);

    return send;
}

// A group definition (0x5F7000). False when an insert's payload can't be sized.
bool readGroup(LyN::Resource::Reader& reader, const LyN::Resource::Resource& resource, SceneMix::Group& group) {
    const u32 version = reader.readU32();
    group.defined = true;
    group.id = reader.readU32();
    group.output = reader.readU32();
    group.level = Millibel(reader.readU32());

    const u32 insertCount = reader.readU32();  // mi_InsertCount
    for (u32 i = 0; i < insertCount; i++) {
        SceneMix::GroupInsert insert;
        insert.type = reader.readU32();

        auto readWords = [&](u32 count) {
            for (u32 k = 0; k < count; k++) insert.data.push_back(reader.readU32());
        };

        // factory 0x5F24D0; an unknown type creates nothing and reads nothing
        switch (insert.type) {
            case kInsertSixFloats:
                // 0x5FE6E0
                insert.version = reader.readU32();
                if (insert.version) readWords(kInsertSixFloatsCount);
                break;

            case kInsertOneValue:
                // 0x5FE650: the value is read either way; version 0 resets it to 5000
                insert.version = reader.readU32();
                readWords(1);
                if (!insert.version) insert.data[0] = kInsertOneValueDefault;

                break;

            case kInsertFourWords:
                // 0x5FE520
                insert.version = reader.readU32();
                if (insert.version) readWords(kInsertFourWordsCount);
                break;

            case kInsertNested:
                // 0x5FE870: version 0 loads a nested object of its own class
                insert.version = reader.readU32();
                if (!insert.version) return false;
                break;

            default:
                continue;
        }

        group.inserts.push_back(std::move(insert));
    }

    for (int aux = 0; aux < int(SceneMix::kAuxSlotCount); aux++) {
        if (reader.readU32() != 0) group.auxSends[aux] = readAuxSend(reader, resource);
    }

    if (version != 0) group.flags = reader.readU32();

    return true;
}

}  // namespace

SceneMix parseSceneMix(const LyN::Resource::Resource& resource) {
    resource.expectTag("SMX_");
    LyN::Resource::Reader reader(resource.data());

    SceneMix mix;
    const u16 count = reader.readU16();

    mix.version = reader.readU16();
    mix.groups.resize(count);
    if (mix.version >= kVersionFirstUnsupported)
        throw Gear::LoadError(Gear::format("scene mix version %#x not supported", mix.version));

    auto groupAt = [&](u32 index) -> SceneMix::Group& {
        if (index >= mix.groups.size()) throw Gear::LoadError(Gear::format("scene mix group %u out of range", index));

        return mix.groups[index];
    };

    // curve references go through the reference table (0x5E62B0)
    auto nextKey = [&] {
        const size_t at = reader.pos();

        return resource.keyAt(at, reader.readU32());
    };

    bool walking = true;

    while (walking && reader.remaining() >= 4) {
        const u32 tag = reader.readU32();

        switch (tag) {
            case kTagAuxEffect: {
                // aux effect slot, type, then its class's inner tag stream
                const u32 slot = reader.readU32();
                const u32 type = reader.readU32();
                if (slot < mix.auxTypes.size()) mix.auxTypes[slot] = type + 1;

                SceneMix::ReverbPreset ignored;
                SceneMix::ReverbPreset& preset = slot < mix.reverb.size() ? mix.reverb[slot] : ignored;

                if (type == kEffectNone) {
                    // Class 3 (0x5F7840, vtable 0xC8DA3C): no effect. Its Load (vt+4, 0x5F7880) reads nothing and
                    // returns 1, and the factory 0x5EBE20 gives it the type 3 that 0x5D8E70 turns into no platform
                    // effect, so its aux voice is silent (0x5D86A0 mutes a voice without an effect). The project mix
                    // gives all four slots this one (the walk goes on with the next tag), and a slot falls back to
                    // it when no snapshot has a preset (0x5DDF90)
                    preset = {};
                    preset.defined = true;
                    preset.type = kEffectNone;

                    break;
                }

                if (!readAuxPreset(reader, type, &preset)) walking = false;

                break;
            }

            case kTagOldGroup: {
                // old group definition
                SceneMix::Group& group = groupAt(reader.readU32());
                group.defined = true;
                group.id = reader.readU32();
                group.output = reader.readU32();
                group.level = Millibel(reader.readU32());
                reader.skip(4);  // mi_InsertCount (reset to 0)

                break;
            }

            case kTagAuxSend: {
                // an aux send of a group: group index, slot, then the send
                const u32 index = reader.readU32();
                const u32 slot = reader.readU32();

                SceneMix::Group::AuxSend send;
                if (mix.version < kVersionAuxSendWithCurve) {
                    send.present = true;
                    send.flags = reader.readU32();
                    send.level = Millibel(reader.readU32());
                } else {
                    send = readAuxSend(reader, resource);
                }

                if (slot < SceneMix::kAuxSlotCount) groupAt(index).auxSends[slot] = send;

                break;
            }

            case kTagFadeInCurve:
                mix.fadeInCurve = nextKey();
                if (mix.version > kVersionAuxSendWithCurve) mix.inTime = reader.readF32();
                break;

            case kTagFadeOutCurve:
                mix.fadeOutCurve = nextKey();
                if (mix.version > kVersionAuxSendWithCurve) mix.outTime = reader.readF32();
                break;

            case kTagPriority:
                mix.priority = reader.readU32();
                break;

            case kTagBlendCurve:
                mix.blendCurve = nextKey();

                break;

            case kTagGroup:
                // group definition
                if (!readGroup(reader, resource, groupAt(reader.readU32()))) walking = false;
                break;

            case kTagTime:
                mix.time = reader.readF32();
                break;

            case kTagGroupNames: {
                // group names
                const u32 nameCount = reader.readU32();
                const u32 size = reader.readU32();

                for (u32 i = 0; i < nameCount; i++) {
                    const char* text = reinterpret_cast<const char*>(reader.take(size));
                    setName(mix, i, std::string(text, strnlen(text, size)));
                }

                break;
            }

            case kTagSkippedWords:
                reader.skip(size_t(reader.readU32()) * kWordBytes);
                break;

            case kTagFlags:
                mix.flags = reader.readU16() & kSnapshotFlagsMask;
                break;

            case kTagNearFar:
                mix.nearFar = true;
                mix.near = reader.readF32();
                mix.far = reader.readF32();
                break;

            case kTagExcludedFiles:
                // the keys go through the reference table (0x5E62B0)
                mix.excludedFiles = reader.readU32();

                for (u32 i = 0; i < mix.excludedFiles; i++) mix.excludedKeys.push_back(nextKey());
                break;

            case kTagTrashInt:
            case kTagTrashBool:
                // i32_Trash, b_Trash
                reader.skip(4);
                break;

            case kTagMixFiles: {
                // mu_MixFileCount: all the keys, then all the levels (0x5EA460 loads both arrays in step)
                mix.mixFiles = reader.readU32();

                for (u32 i = 0; i < mix.mixFiles; i++) {
                    SceneMix::MixFile file;
                    file.key = nextKey();
                    file.level = Millibel(reader.readU32());
                    mix.mixFileLevels.push_back(file);
                }

                break;
            }

            case kTagOverriding:
                mix.overriding = reader.readU32();
                break;

            case kTagParamVolume: {
                // 0x5EABC0 makes the object, 0x5F7250 loads it: a version (anything but 0 reads no more)
                mix.paramVolume.present = true;
                if (reader.readU32() != 0) break;

                SceneMix::ParamVolume& volume = mix.paramVolume;
                volume.mode = reader.readU32();
                volume.mute = reader.readU32();
                volume.source = reader.readU32();
                volume.smooth = reader.readF32();
                volume.rate = reader.readF32();  // +0x14 is read before +0x10
                volume.target = reader.readF32();
                volume.curveKey = nextKey();

                break;
            }

            case kTagAutoDucking:
                mix.autoDucking = reader.readU32();
                break;

            case kTagEnd:
                mix.complete = true;

                // 0x5EA460's end: older versions are exempt from the world's pause, and before 0x100B a flag
                // bit 0x40 is set
                if (mix.version < kVersionPauseExempt) mix.flags |= kFlagsPauseExempt;
                if (mix.version < kVersionFlag40) mix.flags |= kFlagBit40;

                return mix;

            default:
                // an unknown tag reads nothing and the next word is taken as the next tag
                break;
        }
    }

    readNames(resource.data(), reader.pos(), mix);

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
    for (const Group& group : groups) {
        if (group.defined && group.id == id) return &group;
    }

    return nullptr;
}

Millibel SceneMix::chainLevel(u32 id) const {
    i64 sum = 0;

    // the tree is shallow; the depth limit guards against cycles
    for (int depth = 0; depth < kMaxChainDepth; depth++) {
        const Group* group = find(id);
        if (!group) break;

        sum += group->level;
        if (group->output >= kDeviceOutput || group->output == group->id) break;

        id = group->output;
    }

    return clampMb(sum);
}

}  // namespace LyN::Sound
