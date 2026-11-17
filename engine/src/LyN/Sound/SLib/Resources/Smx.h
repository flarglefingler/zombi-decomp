#pragma once

#include <array>
#include <string>
#include <vector>

#include "Resource/ResourceContainer.h"
#include "Sound/SLib/Mixer/Volume.h"

// Scene mixes (.smx, tag SMX_, version 0x100B; SLib type 5). Loader 0x5EA460: u16 group
// count, u16 version, then u32 tags until -1. The project's default mix, _Smx_Config.smx
// (default.cfg SND_SceneMix), defines the bus tree ("groups"): each group has a parent
// (mu_OutputId) and a level. Any other .smx is a snapshot: played as an instance (a
// multi-player's child, a sound field's mix bank item), it adds its groups' levels to those
// buses while it lasts (0x5DBF40 -> 0x5DFB20). Format notes: docs/formats/sound.md.
namespace LyN::Sound {

struct SceneMix {
    // The number of aux slots (the reverb and echo buses) a mix configures, and a snapshot's default priority.
    static constexpr u32 kAuxSlotCount = 4;
    static constexpr u32 kDefaultPriority = 0x80;

    // An aux slot's effect preset (the slot's effect class, 0x5EBE20): type 1, the room reverb, or type 0,
    // the echo (words 0..2: the level in mB, the delay in seconds and the feedback, the last two floats).
    struct ReverbPreset {
        bool defined = false;
        u32 type = 1;

        // Type 1, EA55 version 3 (0x5F8C30): the 13 native parameter words read by the PC
        // executable. Word 0 is the wet level in millibels; 1 is reflections delay in ms;
        // words 2..4 pack 12 byte parameters; 5..12 are room filter, gains, decay, density
        // and size. The DSP using them is intentionally not XAPOFX bit-exact.
        std::array<u32, 13> words{};

        Millibel wetLevel() const { return Millibel(words[0]); }
        Millibel echoLevel() const { return Millibel(words[0]); }  // type 0
        f32 echoDelay() const;                                     // seconds
        f32 echoFeedback() const;
        u32 reflectionsDelay() const { return words[1]; }
        f32 roomFilterFreq() const;
        f32 roomFilterMain() const;
        f32 roomFilterHF() const;
        f32 reflectionsGain() const;
        f32 reverbGain() const;
        f32 decayTime() const;
        f32 density() const;
        f32 roomSize() const;
    };

    std::array<ReverbPreset, kAuxSlotCount> reverb;  // aux slots, tag 3 / type 1
    std::array<u32, kAuxSlotCount> auxTypes{};  // tag 3: the effect class of each slot, its type + 1 (0: none) [tools]

    // A group-level insert (factory 0x5F24D0; each class's Load at its vtable + 4).
    // Types: 0 is 6 floats (defaults 1, 1, -1, -1, 1, 1), 1 is one u32 (5000 by default; 1000 in the
    // heartbeat snapshot), 2 is 4 x u32, 3 is a nested object. None is applied.
    struct GroupInsert {
        u32 type = 0;
        u32 version = 0;
        std::vector<u32> data;
    };

    struct Group {
        struct AuxSend {
            bool present = false;
            u32 flags = 0;
            Millibel level = kSilence;
            u32 curveKey = 0;
        };

        bool defined = false;
        u32 id = 0;  // mapo_GroupDef[u]->mu_GroupId
        u32 output = 0;  // mu_OutputId: the parent group; >= 0x80000000 = the device
        Millibel level = 0;  // mi_GroupLevel
        u32 flags = 0;  // +0xC (group version != 0): bit 0 = the level overrides (0x5DF0B0)

        // instead of adding; not implemented
        std::vector<GroupInsert> inserts;
        std::array<AuxSend, kAuxSlotCount> auxSends;  // 0x5F6EA0, one send per aux slot
        std::string name;  // tag 10's name table, when the walk gets there
    };

    u16 version = 0;
    std::vector<Group> groups;  // by group index

    // Snapshot fields (the resource's offsets; constructor 0x5D6640 gives the defaults).
    u32 fadeInCurve = 0;  // tag 4 (+0x18), over mf_InTime (+0x2C)
    u32 fadeOutCurve = 0;  // tag 5 (+0x1C), over mf_OutTime (+0x30)
    u32 blendCurve = 0;  // tag 7 (+0x20): a weight for the fades (not used by levels)
    f32 inTime = 0;
    f32 outTime = 0;
    u32 priority = kDefaultPriority;  // tag 6 mu_Priority (+0x24): which override wins
    f32 time = 0;  // tag 9 mf_Time (+0x28): the snapshot stops itself after this; 0 never
    u16 flags = 0;  // tag 12 (& 0x3F9C)
    bool nearFar = false;  // tag 13 (+0x44): mf_Near / mf_Far weight by distance (0x5DBB80)
    f32 near = 5;
    f32 far = 10;
    u32 excludedFiles = 0;  // tag 14 mu_ExcludedFileCount (+0x50)
    std::vector<u32> excludedKeys;  // its keys (+0x54): the sets this snapshot's group levels do not touch
    u32 mixFiles = 0;  // tag 17 mu_MixFileCount (+0x58)

    // The per-file levels (0x5E04B0): the keys (+0x5C) and the levels (+0x60)
    struct MixFile {
        u32 key = 0;
        Millibel level = 0;
    };

    std::vector<MixFile> mixFileLevels;
    u32 overriding = 0;  // tag 18 mb_MixIsOverriding (+0x64): the per-file levels replace instead of add

    // Tag 19 (+0x68; object 0x5EABC0, loader 0x5F7250): a curve of one of the game's values (time, an instance
    // parameter or a global parameter) whose y, in dB, is added to the snapshot's volume while it lives.
    // The exe gives the object no name; ParamVolume is ours.
    struct ParamVolume {
        bool present = false;

        // +0x00 beyond the curve's x range: 0 wraps, 1 holds the end, 3 moves to `target`, else clamps
        u32 mode = 2;
        u32 mute = 0;  // +0x04 not 0: the curve is followed but the volume is not changed
        u32 source = 1;  // +0x08 0 time, 1..16 instance parameter, 0x11..0x30 global parameter
        f32 smooth = 1;  // +0x0C how far the smoothed x moves toward the source each update
        f32 target = 0;  // +0x10 mode 3: the y it moves to
        f32 rate = 0;  // +0x14 mode 3: the time that move takes
        u32 curveKey = 0;  // +0x18
    };

    ParamVolume paramVolume;
    u32 autoDucking = 0;  // tag 20 m_autoExclusiveDucking.on (+0x6C): 0x5D68F0 caps the weights (Mix.h)
    bool complete = false;  // the walk reached the end tag (else a class-sized payload stopped it)

    // The sum of the levels from `group` up to the master (a bus's effective level).
    Millibel chainLevel(u32 group) const;
    const Group* find(u32 id) const;
};

SceneMix parseSceneMix(const LyN::Resource::Resource& resource);  // throws core::LoadError

}  // namespace LyN::Sound
