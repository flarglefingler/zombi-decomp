#pragma once

#include "Gear/Core/Types.h"

namespace LyN::Motion {

struct Shape;

// The collision groups' query flags (the physics object's table at +0xC8, 8 bytes per group,
// filled by 0x647340) and the bits a shape keeps from its file (0x645320: 0x4..0x80). A shape with
// m_flags 0x10 takes its query flags from its group, but for those bits (0x7A82A0 -> 0x647F00).
// A query's mask (the query params' +0x10, 0x52801 by default, 0x6400A0) selects the shapes
// whose flags share a bit with it [I: the library's test isn't traced].
u64 groupQueryFlags(u32 group);
u64 queryFlags(const Shape& shape);

// The collision groups' rules (the physics object's +0x28 + 8g, filled by 0x6460A0 from the 20 x 20
// table at 0xDA7838: bit c when the cell (min(g, c), max(g, c)) is 1; 0x6451C0 reads them;
// docs/formats/motion.md 3). Groups past 19: none.
u64 groupRules(u32 group);

// A shape's rules: the group's with m_flags 0x8 (0x7A82A0 at the load, 0x7A7BE0), else the file's
u64 collisionRules(const Shape& shape);

constexpr u64 kDefaultQueryMask = 0x52801;

}  // namespace LyN::Motion
