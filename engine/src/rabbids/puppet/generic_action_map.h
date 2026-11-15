#pragma once

#include <map>
#include <utility>
#include <vector>

#include "abi/handles.h"
#include "gear/types.h"

// A generic-action map (the puppets' "generic" actions: the gamecode names what to play by a
// generic id, such as an obstacle's m_InteractionAnimation 0x1000004, and each kind of puppet maps
// it to an action of its kit): a sorted tree keyed by (generic id, puppet category), each entry a
// list of actions (the action and its variations) and a byte saying a stored pick is reused. The
// maps are global, one per kind of puppet (0x10273CF0: 11 of them, made on first use); the
// first-person puppet's is map 9, filled once by its vt+0x144 (0x10074D10).
namespace rabbids {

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
    void add(zd_MDF* kit, u32 generic, i32 action, i32 category, bool reuse);

    // 0x100D1650: the entry (generic, category) made or emptied, its reuse flag set, then `action`
    // and its variations added (0x100D12F0)
    void replace(zd_MDF* kit, u32 generic, i32 action, i32 category, bool reuse);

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

}  // namespace rabbids
