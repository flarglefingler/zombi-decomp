#pragma once

#include "core/types.h"

namespace motion {

struct Shape;

// The collision groups' query flags (the physics object's table at +0xC8, 8 bytes per group,
// filled by 0x647340) and the bits a shape keeps from its file (0x645320: 0x4..0x80). A shape with
// m_flags 0x10 takes its query flags from its group, but for those bits (0x7A82A0 -> 0x647F00).
// A query's mask (the query params' +0x10, 0x52801 by default, 0x6400A0) selects the shapes
// whose flags share a bit with it [I: the library's test isn't traced].
u64 groupQueryFlags(u32 group);
u64 queryFlags(const Shape& shape);

constexpr u64 kDefaultQueryMask = 0x52801;

}  // namespace motion
