#pragma once

#include "MotionLibrary/material.h"
#include "MotionLibrary/Shapes/ShapesShape.h"

// What the mesh overlap routines test a triangle's material against, in a mesh with per-triangle
// materials (a mesh without them keeps every triangle). The pair's two entries share the routine
// (docs/formats/motion_library.md 9.3):
//  - vt+8 (0x91EE90 for a box, 0x91CF20 for a sphere), which a query's overlap asks: the triangle
//    material's queriesFlags (+0x1C) against the query's two masks, a bit shared with `any` and all
//    of `all`;
//  - vt+4 (0x91E730 for a box, 0x91C940 for a sphere), which a zone's overlap asks: the materials'
//    own pair filter, the triangle's rules (+0x30 / +0x34) against the other shape's material's
//    group (+0x28 / +0x2C) or its rules against the triangle's group, either way on either word
//    (materialsMeet, MotionLibrary/material.h).
namespace LyN::MotionLibrary {

struct MeshOverlapFilter {
    bool byGroups = false;  // vt+4; else vt+8
    u32 materialAny = ~0u;  // vt+8's masks
    u32 materialAll = 0;

    static MeshOverlapFilter query(u32 any, u32 all) { return {false, any, all}; }
    static MeshOverlapFilter pair() { return {true, ~0u, 0}; }

    // Whether a triangle of material `triangle` is tested against `other` (the pair's other shape)
    bool admits(const Material& triangle, const Shape& other) const {
        if (byGroups)
            return materialsMeet(other.hitMaterial() ? *other.hitMaterial() : Material::defaultMaterial(), triangle);
        const u32 flags = triangle.queriesFlags;
        return (materialAny & flags) != 0 && (flags & materialAll) == materialAll;
    }
};

}  // namespace LyN::MotionLibrary
