#pragma once

#include <memory>
#include <vector>

#include "rabbids/behaviours/behaviour.h"

// A behaviour table (the actor's +0x324, set by its vt+0x104: +4 the slots, 16 bytes each, a
// factory, the priority, the channels, the blocked channels; +8 their count; 0x1025D380 registers
// one). The actor's CanDo reads a slot (0x10255190); its starts accept a behaviour whose id has a
// slot (0x10253F60, 0x10253DA0) and the resumable ones make theirs from the slot's factory
// (0x1025D300). The player's (the global *(0x1036DC98), filled by 0x1000CF80) and the zombies'
// (DAT_10366930, filled by 0x10090620: rabbids/behaviours/bunny/bunny_behaviour_table.cpp). docs/player.md,
// Behaviours; docs/gameplay/zombies.md 4.3.
namespace rabbids {

struct zd_BehaviourSlot {
    std::unique_ptr<zd_Behaviour> (*factory)() = nullptr;  // null: not implemented here
    i32 priority = 0;
    u32 channels = 0;
    u32 blocked = 0;
    bool registered = false;
};

class zd_BehaviourTable {
public:
    using Factory = std::unique_ptr<zd_Behaviour> (*)();
    explicit zd_BehaviourTable(size_t count) : slots_(count) {}

    // 0x1025D380: a slot registered (its factory null when the behaviour isn't mirrored)
    void add(i32 id, Factory factory, i32 priority, u32 channels, u32 blocked);

    // The slot of `id`, null when the table has none (0x1025D360 / 340 / 320 give 0 past the end)
    const zd_BehaviourSlot* slot(i32 id) const;

    // 0x1025D300: a new behaviour of `id` from its slot's factory, null without one
    std::unique_ptr<zd_Behaviour> create(i32 id) const;

private:
    std::vector<zd_BehaviourSlot> slots_;
};

// The player's table (*(0x1036DC98), 0x1000CF80: 0x60 slots)
const zd_BehaviourTable& zd_PlayerBehaviourTable();

// The zombies' (DAT_10366930, 0x10090620; rabbids/behaviours/bunny/bunny_behaviour_table.cpp)
const zd_BehaviourTable& zd_BunnyBehaviourTable();

// The player's table's slot and factory (the player's own code)
inline const zd_BehaviourSlot* zd_BehaviourSlotGet(i32 id) { return zd_PlayerBehaviourTable().slot(id); }
inline std::unique_ptr<zd_Behaviour> zd_BehaviourCreate(i32 id) { return zd_PlayerBehaviourTable().create(id); }

}  // namespace rabbids
