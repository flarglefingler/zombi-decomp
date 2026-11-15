// rabbids::HumanPuppetThird's generic actions: its map (vt+0x144, 0x1007DCC0), which PlayGenericAction
// (vt+0x140, Puppet 0x10273790, rabbids/puppet/puppet.h) reads. docs/player.md, The survivor's puppets.
#include "rabbids/player/human_puppet_third/human_puppet_third.h"
#include "rabbids/puppet/generic_action_map.h"

namespace rabbids {

namespace {

// 0x1007DCC0's list: (generic id, kit action, category, reuse), each added (0x100D13F0) in this
// order; HumanThirdActionKit's actions
constexpr struct {
    u32 generic;
    i32 action;
    i32 category;
    bool reuse;
} kGenericActions[] = {{0x20001, 0x8d, 0, false},    {0x20002, 0x8e, 0, false},    {0x20003, 0x94, 0, false},
                       {0x20024, 0x9b, 0, false},    {0x20025, 0x9c, 0, false},    {0x20026, 0xa2, 0, false},
                       {0x2002d, 0xc8, 0, false},    {0x2002e, 0xc9, 0, false},    {0x20031, 0x12c, 0, false},
                       {0x100000, 0x2, 0, false},    {0x10001c, 0x3, 0, false},    {0x10001d, 0x4, 0, false},
                       {0x1000000, 0xe6, 0, false},  {0x1000001, 0xe6, 0, false},  {0x1000002, 0xe7, 0, false},
                       {0x1000003, 0x20, 0, false},  {0x1000004, 0xe8, 0, false},  {0x1000005, 0xe9, 0, false},
                       {0x100001d, 0xe9, 0, false},  {0x1000006, 0x100, 0, false}, {0x1000007, 0x101, 0, false},
                       {0x1000008, 0x102, 0, false}, {0x1000009, 0x103, 0, false}, {0x1000011, 0x104, 0, false},
                       {0x1000012, 0x105, 0, false}, {0x1000013, 0x110, 0, false}, {0x1000014, 0x111, 0, false},
                       {0x1000015, 0x106, 0, false}, {0x1000016, 0x107, 0, false}, {0x1000017, 0x108, 0, false},
                       {0x1000018, 0x109, 0, false}, {0x1000019, 0x10a, 0, false}, {0x100001a, 0x10b, 0, false},
                       {0x100001b, 0x10c, 0, false}, {0x100001c, 0x10d, 0, false}, {0x100001f, 0x113, 0, false},
                       {0x1000020, 0x114, 0, false}, {0x1000021, 0x115, 0, false}, {0x1000022, 0x116, 0, false},
                       {0x1000023, 0x117, 0, false}, {0x1000024, 0x118, 0, false}, {0x1000025, 0x119, 0, false},
                       {0x1000026, 0x11a, 0, false}, {0x1000027, 0x11b, 0, false}, {0x1000028, 0x11c, 0, false},
                       {0x1000029, 0x120, 0, false}, {0x100002a, 0x121, 0, false}, {0x100002b, 0x122, 0, false},
                       {0x100002c, 0x11d, 0, false}, {0x100002d, 0x11e, 0, false}, {0x100002e, 0x11f, 0, false},
                       {0x100002f, 0x123, 0, false}, {0x1000030, 0x124, 0, false}, {0x1000031, 0x125, 0, false},
                       {0x1000032, 0x126, 0, false}, {0x1000033, 0x127, 0, false}, {0x1000034, 0x128, 0, false},
                       {0x1000038, 0x12d, 0, false}, {0x1000039, 0x12e, 0, false}, {0x100003a, 0x12f, 0, false},
                       {0x1000035, 0x129, 0, false}, {0x1000036, 0x12a, 0, false}, {0x1000037, 0x12b, 0, false},
                       {0x100003b, 0x130, 0, false}, {0x100003c, 0x131, 0, false}, {0x100003d, 0x132, 0, false},
                       {0x100003e, 0x133, 0, false}, {0x100003f, 0x17b, 0, false}, {0x1000040, 0x17c, 0, false},
                       {0x1000041, 0x17d, 0, false}, {0x200001, 0xec, 0, false},   {0x200009, 0xec, 0, false},
                       {0x200018, 0xf9, 0, false},   {0x200014, 0xfb, 0, false},   {0x20000b, 0xed, 0, false},
                       {0x200016, 0xfd, 0, false},   {0x20000c, 0xee, 0, false},   {0x20001b, 0xef, 0, false},
                       {0x20000c, 0xee, 2, false},   {0x20001b, 0xef, 2, false},   {0x200005, 0xf0, 0, false},
                       {0x20000a, 0xf0, 0, false},   {0x200019, 0xfa, 0, false},   {0x200015, 0xfc, 0, false},
                       {0x20000d, 0xf1, 0, false},   {0x200017, 0xfe, 0, false},   {0x20000e, 0xf2, 0, false},
                       {0x200046, 0x138, 0, false},  {0x200047, 0x139, 0, false},  {0x200048, 0x13a, 0, false},
                       {0x200049, 0x13b, 0, false},  {0x200026, 0xf4, 0, false},   {0x20002a, 0xf5, 0, false},
                       {0x20002d, 0xf6, 0, false},   {0x200031, 0xf3, 0, false},   {0x200035, 0xf7, 0, false},
                       {0x200039, 0xf8, 0, false},   {0x200043, 0x1ac, 0, false}};

}  // namespace

GenericActionMap* HumanPuppetThird::genericActionsGet(zd_MDF* kit) {
    // 0x1007DCC0: the global map 10 (0x10273CF0), filled once (0x100D1490: while it's empty) from
    // the kit (the variations of each action, 0x100D12F0)
    GenericActionMap& map = GenericActionMap::get(10);
    if (map.empty())
        for (const auto& e : kGenericActions) map.add(kit, e.generic, e.action, e.category, e.reuse);

    return &map;
}

}  // namespace rabbids
