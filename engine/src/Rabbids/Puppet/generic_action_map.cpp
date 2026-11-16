#include "Rabbids/Puppet/generic_action_map.h"

#include <array>
#include <cstdlib>

#include "Rabbids/Library/interfaces.h"
#include "Rabbids/Library/random.h"

namespace rabbids {

GenericActionMap& GenericActionMap::get(int index) {
    static std::array<GenericActionMap, 11> maps;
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
    auto push = [&](i32 a) {
        for (i32 x : list)
            if (x == a) return;
        list.push_back(a);
    };

    push(action);
    if (!kit) return;
    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    for (i32 a = action + 1; ai.ACT_ActionExists(kit, a) != 0; a++) {
        if ((ai.ACT_ActionCustomBitGet(kit, a, 0) & 0x80) == 0) return;
        push(a);
    }
}

void GenericActionMap::replace(MDF* kit, u32 generic, i32 action, i32 category, bool reuse) {
    // 0x100D1650
    Entry& e = entries_[{generic, category}];
    e.reuse = reuse;
    e.actions.clear();
    add(kit, generic, action, category, reuse);
}

const GenericActionMap::Entry* GenericActionMap::find(u32 generic, i32 category) const {
    auto it = entries_.find({generic, category});
    return it == entries_.end() ? nullptr : &it->second;
}

i32 GenericActionMap::lookup(u32 generic, i32 category, const std::vector<i32>& parents, i32* pick) const {
    // 0x100D14C0
    for (;;) {
        const Entry* e = find(generic, category);
        if (!e && (generic & 0xFFFF0000u) != 0) e = find(generic & 0xFFFF0000u, category);
        i32 action = -1;
        if (e) {
            const i32 count = i32(e->actions.size());
            i32 index;
            if (e->reuse && pick) {
                index = *pick;
            } else if (count == 1) {
                index = 0;
            } else {
                index = i32(g_zd_Random.step()) % std::abs(count);
            }

            if (pick) *pick = index;
            action = e->actions[size_t(index)];
        }

        if (action != -1) return action;

        // The category's parent (the puppet's +0x134 table: 8-byte entries, the parent first)
        i32 parent = category;
        if (u32(category) < parents.size() && parents[size_t(category)] != -1) parent = parents[size_t(category)];
        if (parent == category) return -1;
        category = parent;
    }
}

}  // namespace rabbids
