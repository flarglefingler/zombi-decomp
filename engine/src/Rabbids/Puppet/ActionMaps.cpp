#include "Rabbids/Puppet/ActionMaps.h"

#include <array>
#include <cstdlib>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Library/MsvcRuntime.h"

// ActionMaps (source): the generic action maps (one per kind of puppet: add, replace, lookup with the category's
// parents) and the hit reactions' map (find by HitKey); see ActionMaps.h.
// Was: generic_action_map.h / .cpp, hit_action_map.h / .cpp.
// Specified by docs/player.md and docs/gameplay/melee.md 5.3.

namespace Rabbids {

namespace {

// How many generic action maps there are, one per kind of puppet (0x10273CF0: indexes 0..10).
constexpr size_t kGenericActionMapCount = 11;

// A generic id has its group in the high 16 bits: an entry for the group alone (generic & mask) answers for
// every generic id of the group (0x100D14C0).
constexpr u32 kGenericGroupMask = 0xFFFF0000u;

// Custom bit 0x80 of an action's item 0 marks it as a variation of the action before it (0x100D12F0).
constexpr i32 kVariationCustomBitIndex = 0;
constexpr i32 kVariationCustomBitMask = 0x80;

}  // namespace

GenericActionMap& GenericActionMap::get(int index) {
    static std::array<GenericActionMap, kGenericActionMapCount> maps;
    return maps[size_t(index)];
}

void GenericActionMap::add(MDF* kit, u32 generic, i32 action, i32 category, bool reuse) {
    // 0x100D13F0: the entry, made when new (its +0x10 byte the reuse flag)
    auto it = entries_.find({generic, category});
    if (it == entries_.end()) {
        it = entries_.emplace(std::pair{generic, category}, Entry{}).first;
        it->second.reuse = reuse;
    }

    // 0x100D12F0: the action, then its variations (the next actions while their item 0 has custom
    // bit 0x80), each once
    std::vector<i32>& list = it->second.actions;
    auto pushOnce = [&](i32 candidate) {
        for (i32 existing : list) {
            if (existing == candidate) return;
        }

        list.push_back(candidate);
    };

    pushOnce(action);
    if (!kit) return;

    const ai::AIFunctionTable& functions = *g_AIFunctionTable;
    for (i32 variation = action + 1; functions.ACT_ActionExists(kit, variation) != 0; variation++) {
        if ((functions.ACT_ActionCustomBitGet(kit, variation, kVariationCustomBitIndex) & kVariationCustomBitMask) ==
            0) {
            return;
        }

        pushOnce(variation);
    }
}

void GenericActionMap::replace(MDF* kit, u32 generic, i32 action, i32 category, bool reuse) {
    // 0x100D1650
    Entry& entry = entries_[{generic, category}];
    entry.reuse = reuse;
    entry.actions.clear();
    add(kit, generic, action, category, reuse);
}

const GenericActionMap::Entry* GenericActionMap::find(u32 generic, i32 category) const {
    auto it = entries_.find({generic, category});
    return it == entries_.end() ? nullptr : &it->second;
}

i32 GenericActionMap::lookup(u32 generic, i32 category, const std::vector<i32>& parents, i32* pick) const {
    // 0x100D14C0
    for (;;) {
        // The entry of the exact generic id, else the entry of its group
        const Entry* entry = find(generic, category);
        if (!entry && (generic & kGenericGroupMask) != 0) entry = find(generic & kGenericGroupMask, category);

        i32 action = -1;
        if (entry) {
            const i32 count = i32(entry->actions.size());
            i32 index;
            if (entry->reuse && pick) {
                index = *pick;
            } else if (count == 1) {
                index = 0;
            } else {
                index = i32(g_zd_Random.step()) % std::abs(count);
            }

            if (pick) *pick = index;
            action = entry->actions[size_t(index)];
        }

        if (action != -1) return action;

        // The category's parent (the puppet's +0x134 table: 8-byte entries, the parent first)
        i32 parent = category;
        if (u32(category) < parents.size() && parents[size_t(category)] != -1) parent = parents[size_t(category)];
        if (parent == category) return -1;
        category = parent;
    }
}

HitActionMap& HitActionMap::get() {
    // 0x10273EF0: made on first use
    static HitActionMap map;
    return map;
}

bool HitActionMap::find(const HitKey& key, i32* generic) const {
    // 0x100D0760: the lower bound (0x1008DE40), the end when its key isn't the one asked for
    const auto it = entries_.find(order(key));
    if (it == entries_.end()) return false;
    *generic = it->second;

    return true;
}

}  // namespace Rabbids
