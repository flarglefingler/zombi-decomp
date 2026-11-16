#pragma once

#include <array>
#include <bit>
#include <unordered_map>
#include <vector>

#include "Sound/SLib/Resources/Smx.h"

// The group inserts of the scene-mix snapshots that change what a bus's sets do (SLib +0x1514, one pointer per
// group and insert type). 0x5DBF40 writes the snapshot's weight into each of its group inserts (+8) and 0x5DFB20
// registers it on its group: the highest priority of the frame holds a type (an equal one leaves the first), the
// frame's reset (0x5DF870) and the commit (0x5DF210) empty and rebuild the table, and a lookup (0x5E0430) takes the
// insert of the outermost bus above the set's that has one. The consumers:
//  - type 0, six floats (defaults 1, 1, -1, -1, 1, 1), the pan insert's bounds (0x5F26E0): each axis's scale,
//    minimum and maximum move from the pan insert's own toward the group's by the weight. A helicopter interior
//    that has a scale of 0 centres its sounds.
//  - type 1, one u32: the set's final low-pass cutoff moves toward it (0x5F52A0; System::updateSnapshot).
//  - type 2, four floats (defaults 1): the 3D volume insert's near, mid and far distances and rolloff scale
//    (0x5F3830 via 0x5FB4D0), by the weight.
// Type 3 (a nested object) is in no shipped mix.
namespace LyN::Sound {

struct ActiveGroupInsert {
    u32 priority = 0;
    std::array<f32, 6> values{};  // the insert's words as floats (types 0 and 2)
    f32 weight = 0;               // the snapshot's weight (+8)
};

class GroupInserts {
public:
    void begin() { active_.clear(); }

    // 0x5DFB20: the snapshot's insert of `type` on `group`
    void add(u32 type, u32 group, u32 priority, const std::vector<u32>& words, f32 weight) {
        ActiveGroupInsert insert;

        // The constructors' defaults (0x5FB5D0, 0x5FB440), which a version-0 insert keeps
        if (type == 0) insert.values = {1, 1, -1, -1, 1, 1};
        if (type == 2) insert.values = {1, 1, 1, 1, 0, 0};
        insert.priority = priority;
        for (size_t i = 0; i < words.size() && i < insert.values.size(); i++)
            insert.values[i] = std::bit_cast<f32>(words[i]);
        insert.weight = weight;
        auto [it, added] = active_.try_emplace(key(type, group), insert);
        if (!added && it->second.priority < priority) it->second = insert;
    }

    // 0x5E0430: the insert of `type` at the outermost bus above `group` (itself included) that has one.
    const ActiveGroupInsert* resolve(u32 type, u32 group, const SceneMix& tree) const {
        const ActiveGroupInsert* found = nullptr;
        for (int depth = 0; depth < 16; depth++) {  // the tree is shallow; guards against cycles
            if (const auto it = active_.find(key(type, group)); it != active_.end()) found = &it->second;
            const SceneMix::Group* g = tree.find(group);
            if (!g || g->output >= 0x80000000u || g->output == g->id) break;
            group = g->output;
        }

        return found;
    }

    bool empty() const { return active_.empty(); }

private:
    static u64 key(u32 type, u32 group) { return (u64(type) << 32) | group; }
    std::unordered_map<u64, ActiveGroupInsert> active_;
};

}  // namespace LyN::Sound
