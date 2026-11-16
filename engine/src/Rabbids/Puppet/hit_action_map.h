#pragma once

#include <map>
#include <tuple>

#include "Gear/Core/Types.h"

// The hit reactions' map (the global 0x10273EF0, which an enemy puppet keeps at +0x94C; ours: its
// class's name isn't known): a generic action by the hit's {severity, from behind, bone, dead,
// fall}, a sorted tree (0x1008DE40 its lower bound) compared on the side first, then the severity,
// the bone, the dead flag and the fall. The zombie puppet's vt+0x144 (0x100872F0) fills it once,
// with the generic actions (Rabbids/Zombies/BunnyPuppet/bunny_puppet_generic_actions.cpp); the zombie's reaction
// (BunnyActor vt+0x140) asks it through its puppet (0x100CEEF0). docs/gameplay/melee.md 5.3.
namespace rabbids {

struct HitKey {
    i32 level = 0;    // +0x10: 1 light, 2 medium, 3 heavy
    i32 back = 0;     // +0x14: the attacker behind
    u32 bone = 0;     // +0x18: the hit bone's hash
    bool dead = false;  // +0x1C
    i32 fall = 0;     // +0x20: 1 a leg's fall, 2 / 3 an armoured or a jammer's reaction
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
    static Order order(const HitKey& k) { return {k.back, k.level, k.bone, k.dead, k.fall}; }
    std::map<Order, i32> entries_;
};

}  // namespace rabbids
