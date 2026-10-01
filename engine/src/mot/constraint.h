#pragma once

#include "core/types.h"

// A library constraint's base as the island manager sees it (docs/formats/motion_library.md 5):
// its two bodies (+8, +0xC; B null for a joint to the world), the island it's in (+0x38) and its
// index in that island's list (+0x3C). The joints themselves come with package 3.
namespace mot {

class Body;
class Island;

struct Constraint {
    virtual ~Constraint() = default;
    Body* bodyA = nullptr;    // +8
    Body* bodyB = nullptr;    // +0xC
    Island* island = nullptr; // +0x38
    i32 index = -1;           // +0x3C
};

}  // namespace mot
