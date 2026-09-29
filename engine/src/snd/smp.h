#pragma once

#include <vector>

#include "res/resource.h"

// Multi-players (.smp, tag SMP_, version 6; SLib type 7). Loader 0x5EB350. Children come from
// the reference table: flags 1, role = SLib type (3 set, 5 scene mix, 6 micro, 7 multi-player).
// Format notes: docs/formats/sound.md.
namespace snd {

struct MultiPlayer {
    // 0 plays every child together (e.g. a neon buzz loop + its switch-on clicks; JD4's
    // PlayMultiMode, UNVERIFIED), 1 picks one by chance, 2 switches on a sound variable.
    enum Mode : u32 { All = 0, Random = 1, Switch = 2 };

    u32 version = 0;
    u32 fileCount = 0;
    u16 flags = 0;            // version >= 1
    u32 mode = All;           // version >= 2
    std::vector<u16> chances; // Random: per child
    u8 history = 0;           // Random, version >= 3: no-repeat depth
    u16 variable = 0;         // Switch: the sound variable (Variables_SWITCH.sva)
    u32 defaultValue = 0;     // Switch, version >= 6
    std::vector<u8> switchValues;  // Switch: the variable value that selects each child
    struct Child {
        u32 key = 0;
        u32 type = 0;         // SLib type
    };
    std::vector<Child> children;
};

MultiPlayer parseMultiPlayer(const res::Resource& resource);  // throws core::LoadError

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

Bank parseBank(const res::Resource& resource);  // throws core::LoadError

}  // namespace snd
