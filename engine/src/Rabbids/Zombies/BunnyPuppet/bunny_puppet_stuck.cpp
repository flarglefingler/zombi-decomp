// rabbids::BunnyPuppet's stuck zombie: its three generic maps (0x10086AE0, 0x10086F50, 0x10087060).
// docs/gameplay/zombie_types.md 10.

#include "Rabbids/Zombies/BunnyPuppet/bunny_puppet.h"
#include "Rabbids/Puppet/generic_action_map.h"

namespace rabbids {

namespace {
// The global map `index` into +0x218 (0x10273CF0); made once (0x100D1490) as a copy of map 0
// (0x100D1200) with, in category 0 and without reuse (0x100D13F0), the brain's generics 8 (lying
// still), 9 (waking), 10 (waiting) and 11 (aggressive) and the hits' 0x80030, 0x80043 and the
// death's 0x100020 as these kit actions
void stuckMapSet(GenericActionMap& map, MDF* kit, const i32 (&actions)[7]) {
    if (!map.empty()) return;
    map.copyFrom(GenericActionMap::get(0));
    constexpr u32 kGenerics[7] = {8, 9, 10, 11, 0x80030, 0x80043, 0x100020};
    for (int i = 0; i < 7; i++) map.add(kit, kGenerics[i], actions[i], 0, false);
}
}  // namespace

void BunnyPuppet::stuckMap1Set() {
    // 0x10086AE0: map 4; 608 FirstFake_Stuck_Init, 607 …_Booh, 610 …_WaitNormal, 611
    // …_WaitAggressive, 612 (both hits), 613 (the death)
    GenericActionMap& map = GenericActionMap::get(4);
    actions_.genericMapSet(&map);
    stuckMapSet(map, actions_.kit(), {0x260, 0x25F, 0x262, 0x263, 0x264, 0x264, 0x265});
}

void BunnyPuppet::stuckMap2Set() {
    // 0x10086F50: map 6; 615 Stuck_Init, 616 Stuck_InitUp, 617 Stuck_WaitNormal, 618
    // …_WaitAggressive, 619 / 620 (the hits), 621 Death_Stuck
    GenericActionMap& map = GenericActionMap::get(6);
    actions_.genericMapSet(&map);
    stuckMapSet(map, actions_.kit(), {0x267, 0x268, 0x269, 0x26A, 0x26B, 0x26C, 0x26D});
}

void BunnyPuppet::stuckMap3Set() {
    // 0x10087060: map 5; type 1's but the wake, 609 FirstFake_Stuck_InitUp
    GenericActionMap& map = GenericActionMap::get(5);
    actions_.genericMapSet(&map);
    stuckMapSet(map, actions_.kit(), {0x260, 0x261, 0x262, 0x263, 0x264, 0x264, 0x265});
}

}  // namespace rabbids
