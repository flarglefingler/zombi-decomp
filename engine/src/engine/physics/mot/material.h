#pragma once

#include <string>

#include "core/types.h"

// A library material (0x87BB20, 0x40 bytes; docs/formats/motion_library.md 8.1): friction (+0x18),
// the queries' flags (+0x1C), restitution (+0x20), and a group, rules and a third mask (+0x28,
// +0x30, +0x38), all −1, so the materials' own pair filter always passes. The engine makes the
// .gml's materials through physics::Interface vt+0x78 (0x72BAC0 -> 0x87BD10); a shape without one
// has the library's "Default material" (0x8797C0 -> 0x8E8DD0: friction 0.25, every query flag,
// restitution 0).
namespace mot {

struct Material {
    std::string name;
    f32 friction = 0.25f;     // +0x18
    u32 queriesFlags = ~0u;   // +0x1C
    f32 restitution = 0;      // +0x20

    // 0x8E8DD0: the shared default
    static const Material& defaultMaterial() {
        static const Material m{"Default material", 0.25f, ~0u, 0.0f};
        return m;
    }
};

}  // namespace mot
