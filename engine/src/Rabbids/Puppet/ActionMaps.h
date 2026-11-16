#pragma once

#include <map>
#include <utility>
#include <vector>
#include <tuple>

#include "Abi/Handles.h"
#include "Gear/Types.h"

// ActionMaps (header): the two global tables that turn the gamecode's generic action ids into the actions of a
// puppet's kit.
//   GenericActionMap  one map per kind of puppet (11 of them), keyed by (generic id, puppet category)
//   HitActionMap      the hit reactions' map, keyed by a HitKey (severity, side, bone, dead, fall)
// Was: generic_action_map.h / .cpp, hit_action_map.h / .cpp.
// Specified by docs/player.md and docs/gameplay/melee.md 5.3.

namespace Rabbids {

// A generic-action map (the puppets' "generic" actions: the gamecode names what to play by a
// generic id, such as an obstacle's m_InteractionAnimation 0x1000004, and each kind of puppet maps
// it to an action of its kit): a sorted tree keyed by (generic id, puppet category), each entry a
// list of actions (the action and its variations) and a byte saying a stored pick is reused. The
// maps are global, one per kind of puppet (0x10273CF0: 11 of them, made on first use); the
// first-person puppet's is map 9, filled once by its vt+0x144 (0x10074D10).
class GenericActionMap {
public:
    // 0x10273CF0: the map of that index (0..10).
    static GenericActionMap& get(int index);

    // 0x100D1490: nothing was added yet.
    bool empty() const { return entries_.empty(); }

    // 0x100D1200: this map emptied and made a copy of `other` (the armored and the special
    // zombies' maps start as map 0)
    void copyFrom(const GenericActionMap& other) {
        if (this != &other) entries_ = other.entries_;
    }

    // 0x100D13F0: `action` added to the entry (generic, category) (made with `reuse` when new), if
    // not there yet; then, with a kit, the actions after it whose item 0 has custom bit 0x80 (its
    // variations, 0x100D12F0).
    void add(MDF* kit, u32 generic, i32 action, i32 category, bool reuse);

    // 0x100D1650: the entry (generic, category) made or emptied, its reuse flag set, then `action`
    // and its variations added (0x100D12F0)
    void replace(MDF* kit, u32 generic, i32 action, i32 category, bool reuse);

    // 0x100D14C0: the action of `generic` for a puppet of `category`: the entry (generic, category),
    // else (generic & 0xFFFF0000, category); one of its actions (a gamecode random pick when it
    // has several, or *pick when the entry reuses it and `pick` is given; the pick stored in
    // *pick). Not found: the category's parent (`parents`, −1 none) is tried, until a category is
    // its own parent; −1.
    i32 lookup(u32 generic, i32 category, const std::vector<i32>& parents, i32* pick) const;

private:
    struct Entry {
        std::vector<i32> actions;  // +0x1C / +0x20
        bool reuse = false;        // +0x28
    };

    const Entry* find(u32 generic, i32 category) const;

    std::map<std::pair<u32, i32>, Entry> entries_;
};

// The hit reactions' map (the global 0x10273EF0, which an enemy puppet keeps at +0x94C; ours: its
// class's name isn't known): a generic action by the hit's {severity, from behind, bone, dead,
// fall}, a sorted tree (0x1008DE40 its lower bound) compared on the side first, then the severity,
// the bone, the dead flag and the fall. The zombie puppet's vt+0x144 (0x100872F0) fills it once,
// with the generic actions (Rabbids/Zombies/BunnyPuppet/bunny_puppet_generic_actions.cpp); the zombie's reaction
// (BunnyActor vt+0x140) asks it through its puppet (0x100CEEF0). docs/gameplay/melee.md 5.3.
struct HitKey {
    i32 level = 0;      // +0x10: 1 light, 2 medium, 3 heavy
    i32 back = 0;       // +0x14: the attacker behind
    u32 bone = 0;       // +0x18: the hit bone's hash
    bool dead = false;  // +0x1C
    i32 fall = 0;       // +0x20: 1 a leg's fall, 2 / 3 an armoured or a jammer's reaction
};

class HitActionMap {
public:
    // 0x10273EF0
    static HitActionMap& get();

    bool empty() const { return entries_.empty(); }

    // 0x10086020: the entry of `key` (made with 0 when new) set to `generic`
    void set(const HitKey& key, i32 generic) { entries_[order(key)] = generic; }

    // 0x100D0760 (find): the generic action of exactly `key`; false without one
    bool find(const HitKey& key, i32* generic) const;

private:
    // The tree's order (0x100D0760's compares): the side, the severity, the bone (unsigned), the
    // dead flag, the fall
    using Order = std::tuple<i32, i32, u32, bool, i32>;
    static Order order(const HitKey& key) { return {key.back, key.level, key.bone, key.dead, key.fall}; }
    std::map<Order, i32> entries_;
};

}  // namespace Rabbids
