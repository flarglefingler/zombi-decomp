#pragma once

#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "Gear/Types.h"
#include "Resource/ResourceContainer.h"

// The sound resources that hold sample data and the lists around it.
//   CuePoint, WaveFormat  a .son wave's header: format, frame count, cue points (SLib type 10).
//   SoundHeaders          Data/SoundHeaders.bin: every .son's header, so a voice can be set up without the archive.
//   MultiPlayer           a .smp: plays its children together, by chance or by a switch value (SLib type 7).
//   SwitchVariables       Variables_SWITCH.sva: the sound switch variables and their values (SLib type 8).
//   Bank                  a .snk: an indexed list of sounds the actors address by (bank, index).
// Was: Wave.h (CuePoint, WaveFormat, SoundHeaders), Smp.h (MultiPlayer, SwitchVariables, Bank).
// Specified in docs/formats/sound.md.

namespace LyN::Sound {

// Waves (.son, tag SON, version 0; SLib type 10): the 0x20-byte resource header followed by a
// complete RIFF/WAVE file of little-endian PCM16. Chunks: "LySE" (export settings, no reader
// found), "fmt " (PCM or EXTENSIBLE with a PCM subtype and channel mask 0), "fact" (sample
// count, then "LyN " and a u32), optional "cue " (standard cue points) and "data".
// 32 kHz mono or stereo, a few multichannel music stems. Format notes: docs/formats/sound.md.
struct CuePoint {
    u32 id = 0;
    u32 position = 0;      // dwPosition: in samples at the file's rate
    u32 sampleOffset = 0;  // dwSampleOffset: the same point at 48 kHz (authoring rate)
};

struct WaveFormat {
    // The format tags a wave may carry.
    static constexpr u16 kFormatPcm = 1;
    static constexpr u16 kFormatExtensible = 0xFFFE;

    u16 formatTag = 0;  // 1 PCM, 0xFFFE EXTENSIBLE
    u16 channels = 0;
    u32 sampleRate = 0;
    u16 bitsPerSample = 0;
    u16 blockAlign = 0;
    u32 channelMask = 0;  // EXTENSIBLE only; 0 on every file (stems, not surround)
    u32 frameCount = 0;   // "fact": frames (samples per channel)
    u32 lyseValue = 0;    // "LySE" third u32 (0x7F on VO, 0x3F on most music; meaning unknown)
    u32 dataOffset = 0;   // byte offset of the PCM from the start of the file (header included)
    u32 dataSize = 0;     // bytes of PCM
    std::vector<CuePoint> cues;

    u32 frames() const { return blockAlign ? dataSize / blockAlign : 0; }

    bool playable() const {
        return (formatTag == kFormatPcm || formatTag == kFormatExtensible) && bitsPerSample == 16 && channels > 0;
    }
};

// Parses the header of a .son. `file` may stop right after the data chunk's size field (as
// in SoundHeaders.bin); the PCM itself isn't needed. nullopt if it isn't a SON/RIFF file.
std::optional<WaveFormat> parseWaveHeader(std::span<const u8> file);

// Data/SoundHeaders.bin (loader 0x5D15F0): every .son's header, so a voice can be set up
// without touching the archive that holds the wave (SndStream archives are only streamed).
//   u32 count; count x { u32 key; u32 size; u8 header[size] }
// `header` is the file up to and including the data chunk's size field; file size is always
// header size + data size.
class SoundHeaders {
public:
    bool load(const std::filesystem::path& path);  // false if missing or malformed
    const WaveFormat* find(u32 key) const;
    size_t size() const { return formats_.size(); }

private:
    std::unordered_map<u32, WaveFormat> formats_;
};

// Multi-players (.smp, tag SMP_, version 6; SLib type 7). Loader 0x5EB350. Children come from
// the reference table: flags 1, role = SLib type (3 set, 5 scene mix, 6 micro, 7 multi-player).
// Format notes: docs/formats/sound.md.
struct MultiPlayer {
    // The instance's start (0x5DAED0) by mode: 0 plays every child together (0x5DAF90; e.g. a
    // neon buzz loop + its switch-on clicks, or a sound + a scene-mix snapshot), 1 picks one
    // by chance (0x5EB790), 2 the child whose switch value is the variable's (0x5DB050).
    enum Mode : u32 { kAll = 0, kRandom = 1, kSwitch = 2 };

    u32 version = 0;
    u32 fileCount = 0;
    u16 flags = 0;              // version >= 1
    u32 mode = kAll;            // version >= 2
    std::vector<u16> chances;   // Random: per child
    u8 history = 0;             // Random, version >= 3: no-repeat depth
    u16 variable = 0;           // Switch (+0x2C): the sound variable (Variables_SWITCH.sva)

    // Switch, version >= 6 (+0x34): non-zero registers the instance on the variable
    // (0x5CACA0), so a change while it plays stops its child and starts the new one
    // (0x5E5FE0). No shipped multi-player sets it.
    u32 follow = 0;
    std::vector<u8> switchValues;  // Switch (+0x30): the variable value that selects each child

    struct Child {
        u32 key = 0;   // 0: an empty slot (nothing plays)
        u32 type = 0;  // SLib type
    };

    std::vector<Child> children;

    // Switch: the child for a variable value (0x5EB9F0: the first slot with that value), -1
    // when no slot has it (then nothing plays).
    int switchChild(u8 value) const;
};

MultiPlayer parseMultiPlayer(const LyN::Resource::Resource& resource);  // throws core::LoadError

// Sound switch variables (Variables_SWITCH.sva, tag SVA_; SLib type 8, loader 0x5EBBF0;
// default.cfg SND_SoundVariablesFile): u32 version (<= 1), u16 count, then per variable
// (0x5EBA20): u32 version (< 4), u16 id, u32 flags (non-zero: global), u8 value count, char[64]
// name, u32, and per value u8 value + char[64] name; version 2 adds a u32.
struct SwitchVariables {
    struct Variable {
        u16 id = 0;
        bool global = false;     // +0 != 0: one value shared by every owner (0x5CADB0)
        std::string name;        // "Material", "MC_State"...
        std::vector<u8> values;  // +8: the allowed values; values[0] is the default
        std::vector<std::string> valueNames;
    };

    std::vector<Variable> variables;

    const Variable* find(u32 id) const;  // 0x5D70C0
};

SwitchVariables parseSwitchVariables(const LyN::Resource::Resource& resource);  // throws core::LoadError

// Sound banks (.snk, tag SNK_, version 0; loader 0xC31DE0): an indexed list of sounds. The
// data holds 0x80-byte name slots (stripped in the shipped build); the items are the
// references in order (flags 1, role = SLib type, 0 for an empty item). Actors, the SNF
// ambience and scripts address sounds as (bank, index) (SND_Play, SND_BankItemDurationGet).
struct Bank {
    struct Item {
        u32 key = 0;
        u32 type = 0;  // SLib type; 0 = empty
    };

    std::vector<Item> items;
};

Bank parseBank(const LyN::Resource::Resource& resource);  // throws core::LoadError

}  // namespace LyN::Sound
