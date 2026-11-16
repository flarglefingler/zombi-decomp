// rabbids::BunnyPuppet's radar jammer: her generic map (0x10086BF0). docs/gameplay/zombie_types.md
// 8.1.

#include "Rabbids/Zombies/BunnyPuppet/bunny_puppet.h"
#include "Rabbids/Puppet/generic_action_map.h"

namespace rabbids {

void BunnyPuppet::jammerMapSet() {
    // 0x10086BF0: the global map 2 (0x10273CF0(2)). Every time, Rage (27) loses its children (its
    // has-children flag, +0x138's +0xDD) and RageA, RageB and RageC (38..40) leave the tree (parent
    // −1, random 0, no children), so she stays in Rage, where her map's actions are
    GenericActionMap& map = GenericActionMap::get(2);
    actions_.genericMapSet(&map);  // +0x218
    if (categoryParents_.size() > 40) {
        categoryHasChildren_[27] = 0;
        for (size_t c = 38; c <= 40; c++) {
            categoryParents_[c] = -1;
            categoryRandom_[c] = 0;
            categoryHasChildren_[c] = 0;
        }
    }

    // Made once (0x100D1490) as a copy of map 0 (0x100D1200) with her actions (0x100D1650): the
    // lethal bite 585 JAMMER_CRUNCH_FINISH; in Rage the detections 593..597, the turns 588..592,
    // the waits 598 / 599 and the moves 586 / 587 JAMMER_STD_RAGE; the prepare punch 600 and the
    // punch 601
    if (!map.empty()) return;
    map.copyFrom(GenericActionMap::get(0));
    MDF* kit = actions_.kit();  // P+0xE4
    struct R {
        u32 generic;
        i32 action, category;
    };

    constexpr R kReplaced[] = {
        {0x20000C, 0x249, 0},     {0x5000000, 0x251, 0x1B}, {0x5000002, 0x251, 0x1B}, {0x5000003, 0x252, 0x1B},
        {0x5000004, 0x253, 0x1B}, {0x5000005, 0x254, 0x1B}, {0x5000006, 0x255, 0x1B}, {0x6000000, 0x24C, 0x1B},
        {0x6000001, 0x24C, 0x1B}, {0x6000002, 0x24D, 0x1B}, {0x6000003, 0x24E, 0x1B}, {0x6000004, 0x24F, 0x1B},
        {0x6000005, 0x250, 0x1B}, {0x10000, 0x256, 0x1B},   {0x10001, 0x257, 0x1B},   {0x20057, 0x24A, 0x1B},
        {0x2004F, 0x24B, 0x1B},   {0x20058, 0x24A, 0x1B},   {0x20050, 0x24A, 0x1B},   {0x20051, 0x24B, 0x1B},
        {0x2000006, 0x258, 0},    {0x20001A, 0x259, 0},
    };
    for (const R& r : kReplaced) map.replace(kit, r.generic, r.action, r.category, false);
}

}  // namespace rabbids
