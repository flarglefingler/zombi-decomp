#pragma once

#include <string>

#include "Gear/Core/Types.h"

// A library material (0x87BB20, 0x40 bytes; docs/formats/motion_library.md 8.1): friction (+0x18),
// the queries' flags (+0x1C), restitution (+0x20), and a group, rules and a third mask (+0x28,
// +0x30, +0x38), all −1 as the constructor leaves them and nothing the engine reads sets them
// (so the materials' own pair filter, below, always passes in the data). The engine makes the
// .gml's materials through physics::Interface vt+0x78 (0x72BAC0 -> 0x87BD10); a shape without one
// has the library's "Default material" (0x8797C0 -> 0x8E8DD0: friction 0.25, every query flag,
// restitution 0).
namespace LyN::MotionLibrary {

struct Material {
    std::string name;
    f32 friction = 0.25f;     // +0x18
    u32 queriesFlags = ~0u;   // +0x1C
    f32 restitution = 0;      // +0x20
    u64 group = ~0ull;        // +0x28
    u64 rules = ~0ull;        // +0x30

    // 0x8E8DD0: the shared default
    static const Material& defaultMaterial() {
        static const Material m{"Default material", 0.25f, ~0u, 0.0f};
        return m;
    }
};

// The materials' own pair filter of the contact queries (0x8E1020's second test, the mesh routines'
// per-triangle test in 0x8C1A00, 0x8C1E70, 0x8C22E0): the pair meets when the target's rules share a
// bit with the cast shape's group or the cast shape's rules with the target's group
inline bool materialsMeet(const Material& cast, const Material& target) {
    return ((target.rules & cast.group) | (cast.rules & target.group)) != 0;
}

}  // namespace LyN::MotionLibrary
