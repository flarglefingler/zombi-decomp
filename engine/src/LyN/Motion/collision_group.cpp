#include "Motion/collision_group.h"

#include "Motion/MotionSetup/File.h"

namespace LyN::Motion {

u64 groupQueryFlags(u32 group) {
    // 0x647340 (group 14: 0; groups past 19: none)
    static constexpr u64 kTable[20] = {0xAA, 0x1854,  0x40A8,  0x20A4, 0x200A8,  0x200A8, 0x10064,
                                       0x55, 0x100,   0x200,   0x400,  0x57,     0x10A8,  0x854,
                                       0,    0x40058, 0x800A8, 0x8000, 0x1000A8, 0x2000A8};

    return group < 20 ? kTable[group] : 0;
}

u64 groupRules(u32 group) {
    // 0x6460A0 (the table's cells as each group's rules)
    static constexpr u64 kRules[20] = {0x1012,  0xD9813, 0x40000, 0x40000, 0xD9803, 0x40000, 0,
                                       0x40000, 0x100,   0x200,   0x400,   0x41012, 0xD9813, 0,
                                       0,       0x41012, 0x1012,  0,       0x498BE, 0x1012};

    return group < 20 ? kRules[group] : 0;
}

u64 collisionRules(const Shape& s) { return (s.flags & 0x8) ? groupRules(s.collisionGroup) : s.collisionRules; }

u64 queryFlags(const Shape& s) {
    // 0x7A82A0 -> 0x647F00(flags, group, 0): the bits 0x645320 answers for (0x4, 0x8, 0x10, 0x20,
    // 0x40, 0x80) from the file, the others from the group's
    if (!(s.flags & 0x10)) return s.queryFlags;
    constexpr u64 kFileBits = 0xFC;

    return (s.queryFlags & kFileBits) | (groupQueryFlags(s.collisionGroup) & ~kFileBits);
}

}  // namespace LyN::Motion
