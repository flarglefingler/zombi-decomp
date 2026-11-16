#pragma once

#include "MotionLibrary/body.h"
#include "MotionLibrary/material.h"
#include "MotionLibrary/Queries/query_record.h"
#include "MotionLibrary/Shapes/ShapesShape.h"
#include "MotionLibrary/Shapes/shape_mesh.h"

// A query's filter on the broadphase's proxies and on the bodies' shape entries
// (docs/formats/motion_library.md 9.2).
namespace LyN::MotionLibrary {

// 0x8DF570: an entry answers when its query flags share a bit with the any-mask and hold all of
// the all-mask
inline bool queryFlagsPass(const QueryRecord& q, u64 flags) { return (q.any & flags) != 0 && (q.all & flags) == q.all; }

// 0x889050: a material answers when its queriesFlags share a bit with the materials' any-mask and
// hold all of their all-mask
inline bool materialPasses(const QueryRecord& q, const Material* m) {
    const u32 f = m ? m->queriesFlags : Material::defaultMaterial().queriesFlags;
    return (q.materialAny & f) != 0 && (f & q.materialAll) == q.materialAll;
}

// The per-body tests' entry filter (0x8D41F0, 0x8D47F0): its query flags, and its shape's material
// unless the shape is a mesh with per-triangle materials (its triangles filtered in its cast). The
// flags' 0x80000000 (the groups' rules, 0x8E1020) isn't transcribed: the engine leaves them 0
inline bool entryPasses(const QueryRecord& q, const ShapeEntry& e) {
    const bool perTriangle =
        e.shape->type() == Shape::kTriMesh && !static_cast<const ShapeMesh&>(*e.shape).triangleMaterial.empty();
    if (!queryFlagsPass(q, e.queryFlags)) return false;
    return perTriangle || materialPasses(q, e.shape->material);
}

// [I] The broadphase's walk (0x913A60 for a cast, 0x9132D0 for a box): a proxy whose shapes' query
// flags (or'ed, +0x28) share a bit with the any-mask (0x91407A) and whose box meets the cast's box
// widened by `margin` (a sweep's shape's half extents; the tree's segment test isn't transcribed:
// docs/deviations.md T52; any proxy the segment meets passes, so only the candidates' count
// differs)
inline bool proxyAnswers(const QueryRecord& q, const Body& b, const Aabb& box, Vec3 margin) {
    if ((b.proxy.queryFlags & q.any) == 0) return false;
    const Aabb& a = b.proxy.aabb;
    return !(a.min.x > box.max.x + margin.x || box.min.x - margin.x > a.max.x || a.min.y > box.max.y + margin.y ||
             box.min.y - margin.y > a.max.y || a.min.z > box.max.z + margin.z || box.min.z - margin.z > a.max.z);
}

}  // namespace LyN::MotionLibrary
