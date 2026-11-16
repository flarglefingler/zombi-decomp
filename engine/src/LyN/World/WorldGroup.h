#pragma once

#include <unordered_set>
#include <vector>

#include "BigFile/Archive.h"
#include "Resource/ResourceContainer.h"

// World groups (.wog, tag WOG_, version 2): a level state is one group, which lists worlds and
// nests other groups. Each reference's role: & 3 is 1 for a world, 3 for a group; >> 2 is a
// streaming slot (0 loads now, higher slots are queued). Flattening 0x613670, the "load now"
// filter 0x611920, world loading 0x60E940. Scripts pick the group (WOR_LoadGroup).
namespace LyN::World {

struct WorldGroup {
    struct Entry {
        u32 key = 0;
        bool group = false;  // role & 3 == 3
        u32 slot = 0;        // role >> 2
    };

    std::vector<Entry> entries;
    struct Placement {       // section 1: position offsets (only MAP_kit uses them)
        u32 key = 0;
        f32 offset[3] = {};
    };

    std::vector<Placement> placements;
};

WorldGroup parseWorldGroup(const LyN::Resource::Resource& resource);  // throws core::LoadError

// The worlds a group loads now: slot-0 entries, nested groups flattened, in order, without
// the kit groups (MAP_kit, _kit_ZombiePuppet_*: templates the game clones, placed near the
// origin). With `allSlots` (the tools' --all-slots, a viewing aid, not the game's behaviour), the
// later slots' too: the rooms the game streams in behind its doors (docs/levels.md, Streaming:
// rooms behind doors).
std::vector<u32> worldsToLoad(const LyN::BigFile::Library& lib, u32 groupKey, bool allSlots = false);

// The worlds of the zombie kit a level state names: the `_kit_ZombiePuppet_<area>.wog` group in its
// tree (through its common wog: SafeHouse_Common, Buckingham_CommonFront...), flattened, in the group's
// order. Each area's kit holds the managers of the families its zombies may be (and the heads,
// accessories, colours and materials every area shares); worldsToLoad leaves the group out. Empty for a
// state without one (docs/gameplay/zombies.md 7.7, Per level).
std::vector<u32> zombieKitWorlds(const LyN::BigFile::Library& lib, u32 groupKey);

// The kit worlds every level state also loads (MAP_kit.wog, flattened): templates the game
// clones, and the global render modifiers of _kit_RDP (Culling.rdp: the camera's clip planes)
// and _kit_PC_character.
std::vector<u32> kitWorlds(const LyN::BigFile::Library& lib);

// A kit world's object that carries a prefab group (component class 4), with its world: _kit_interne's
// PFB_GPE_SafeChest_New (the Safe House chest, GPE_SafeChest_BaseNew, its lid and its points), the
// only one in the data. The exe loads every kit object at the boot (MAP_kit, 0x45B830) and a group's
// members with it (0x7E0D40 through zd_OBJ_LoadCallback 0x6E9740), in world space: in every map.
// Read once per library (the kit worlds' objects), in the kit worlds' order.
struct KitGroup {
    u32 worldKey = 0;
    u32 objectKey = 0;
};

const std::vector<KitGroup>& kitGroups(const LyN::BigFile::Library& lib);

// The objects a level state's load leaves in the loader's table (0xB88970, where loa::Interface
// vt+0x28, 0xB92EE0 -> 0xB88A00, looks a key up: OBJ_IsLoaded 0x6CEFA0, ai::EngineInterface vt+0x18
// 0x6DAB30, a trigger's parameters 0x1000B920, a trigger's object 0x6DBA50). Only three loaders
// make objects, zd_OBJ_LoadCallback's (0x6E9740) callers: a world's object list (zd_WOR_Load
// 0x6A35F0, for each world of the state's slot 0, kits included: 0x60E940), a prefab group's members
// (0x7E0D40) and a table's object group's (0x7A66B0, through the .tbl's group reference). With them
// the kit worlds MAP_kit names (the boot's load, 0x45B830; [I] kept by every state as the host keeps
// them, T10). A lookup reads no file, so a key outside this set finds none (docs/gameplay/flow/
// scripts.md 8). Empty when the key isn't a world group (a world list's run): not known.
// includeFixedKits is false for the additional groups passed by the session loading request.
std::unordered_set<u32> loadedObjects(const LyN::BigFile::Library& lib, u32 groupKey, bool includeFixedKits = true);

}  // namespace LyN::World
