#pragma once

#include <string>
#include <vector>

#include "Resource/ResourceContainer.h"

// Multi-players (.smp, tag SMP_, version 6; SLib type 7). Loader 0x5EB350. Children come from
// the reference table: flags 1, role = SLib type (3 set, 5 scene mix, 6 micro, 7 multi-player).
// Format notes: docs/formats/sound.md.
namespace LyN::Sound {

struct MultiPlayer {
    // The instance's start (0x5DAED0) by mode: 0 plays every child together (0x5DAF90; e.g. a
    // neon buzz loop + its switch-on clicks, or a sound + a scene-mix snapshot), 1 picks one
    // by chance (0x5EB790), 2 the child whose switch value is the variable's (0x5DB050).
    enum Mode : u32 { kAll = 0, kRandom = 1, kSwitch = 2 };

    u32 version = 0;
    u32 fileCount = 0;
    u16 flags = 0;            // version >= 1
    u32 mode = kAll;           // version >= 2
    std::vector<u16> chances; // Random: per child
    u8 history = 0;           // Random, version >= 3: no-repeat depth
    u16 variable = 0;         // Switch (+0x2C): the sound variable (Variables_SWITCH.sva)

    // Switch, version >= 6 (+0x34): non-zero registers the instance on the variable
    // (0x5CACA0), so a change while it plays stops its child and starts the new one
    // (0x5E5FE0). No shipped multi-player sets it.
    u32 follow = 0;
    std::vector<u8> switchValues;  // Switch (+0x30): the variable value that selects each child
    struct Child {
        u32 key = 0;          // 0: an empty slot (nothing plays)
        u32 type = 0;         // SLib type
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
        bool global = false;          // +0 != 0: one value shared by every owner (0x5CADB0)
        std::string name;             // "Material", "MC_State"...
        std::vector<u8> values;       // +8: the allowed values; values[0] is the default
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
