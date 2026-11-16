// rabbids::BunnyPuppet's super zombie rush: its generic map (0x10087170). docs/gameplay/zombie_types.md
// 7.1.

#include "Rabbids/Zombies/BunnyPuppet/bunny_puppet.h"
#include "Rabbids/Puppet/generic_action_map.h"

namespace rabbids {

void BunnyPuppet::superMapSet() {
    // 0x10087170: the global map 3 (0x10273CF0(3)); made once (0x100D1490) as a copy of map 0
    // (0x100D1200) with, in categories 0x1B (Rage) and 0x26 (RageA), the walk 0x20057, the close
    // range 0x2004F and the roam 0x20058 replaced by kit actions 603 SUPER_STD_RAGE / 604 its close
    // range / 603, and in 0x27 (RageB) by 605 / 606 / 605 (0x100D1650)
    GenericActionMap& map = GenericActionMap::get(3);
    actions_.genericMapSet(&map);  // +0x218
    if (!map.empty()) return;
    map.copyFrom(GenericActionMap::get(0));
    MDF* kit = actions_.kit();  // P+0xE4
    struct R {
        u32 generic;
        i32 action, category;
    };

    constexpr R kReplaced[] = {
        {0x20057, 0x25B, 0x1B}, {0x2004F, 0x25C, 0x1B}, {0x20058, 0x25B, 0x1B},
        {0x20057, 0x25B, 0x26}, {0x2004F, 0x25C, 0x26}, {0x20058, 0x25B, 0x26},
        {0x20057, 0x25D, 0x27}, {0x2004F, 0x25E, 0x27}, {0x20058, 0x25D, 0x27},
    };
    for (const R& r : kReplaced) map.replace(kit, r.generic, r.action, r.category, false);

    // Category 40 (RageC) cut out of the tree (+0x138's entry 40: parent −1, random 0, no
    // children). Only here, where the map is made: the first super zombie's puppet alone
    // (known-bugs.md #95)
    if (categoryParents_.size() <= 40) return;  // (the tree is the reset's, which comes first)
    categoryParents_[40] = -1;
    categoryRandom_[40] = 0;
    categoryHasChildren_[40] = 0;
}

}  // namespace rabbids
