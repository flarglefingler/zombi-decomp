#pragma once

#include <vector>

#include "big/archive.h"
#include "res/resource.h"

// World groups (.wog, tag WOG_, version 2): a level state is one group, which lists worlds and
// nests other groups. Each reference's role: & 3 is 1 for a world, 3 for a group; >> 2 is a
// streaming slot (0 loads now, higher slots are queued). Flattening 0x613670, the "load now"
// filter 0x611920, world loading 0x60E940. Scripts pick the group (WOR_LoadGroup).
namespace wor {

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

WorldGroup parseWorldGroup(const res::Resource& resource);  // throws core::LoadError

// The worlds a group loads now: slot-0 entries, nested groups flattened, in order, without
// the kit groups (MAP_kit, _kit_ZombiePuppet_*: templates the game clones, placed near the
// origin). With `allSlots` (the tools' --all-slots, a viewing aid, not the game's behaviour), the
// later slots' too: the rooms the game streams in behind its doors (docs/levels.md, Streaming:
// rooms behind doors).
std::vector<u32> worldsToLoad(const big::Library& lib, u32 groupKey, bool allSlots = false);

// The kit worlds every level state also loads (MAP_kit.wog, flattened): templates the game
// clones, and the global render modifiers of _kit_RDP (Culling.rdp: the camera's clip planes)
// and _kit_PC_character.
std::vector<u32> kitWorlds(const big::Library& lib);

// A kit world's object that carries a prefab group (component class 4), with its world: _kit_interne's
// PFB_GPE_SafeChest_New (the Safe House chest, GPE_SafeChest_BaseNew, its lid and its points), the
// only one in the data. The exe loads every kit object at the boot (MAP_kit, 0x45B830) and a group's
// members with it (0x7E0D40 through zd_OBJ_LoadCallback 0x6E9740), in world space: in every map.
// Read once per library (the kit worlds' objects), in the kit worlds' order.
struct KitGroup {
    u32 worldKey = 0;
    u32 objectKey = 0;
};
const std::vector<KitGroup>& kitGroups(const big::Library& lib);

}  // namespace wor
