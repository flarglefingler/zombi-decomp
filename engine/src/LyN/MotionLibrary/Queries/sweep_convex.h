#pragma once

#include "MotionLibrary/Queries/conservative_advance.h"
#include "MotionLibrary/Queries/query_record.h"

// A sweep against a convex shape (docs/formats/motion_library.md 9.3), one routine per pair of
// GJK sides: 0x8BC5D0 sphere–sphere, 0x8BB990 –box, 0x8BD400 –capsule, 0x8BC110 –hull (a swept
// sphere), 0x8BCB60, 0x8BBB60, 0x8BCE50, 0x8BC2E0 (a swept capsule). The shape A (still, radius
// rA) and the swept B (radius rB, moving by the record's direction × its length, the w lane
// cleared) by conservative advancement (32 iterations); a hit, when there's a list for it, at
// A's surface point with the normal from A to B, its distance the time × the length (0x8E09B0:
// sub-index −1). Without a list (the any-hit test) the first hit returns at once. The flags'
// 0x2 (a second, reverse cast from the sweep's end) isn't transcribed: the engine's queries leave
// the flags 0.
namespace LyN::MotionLibrary {

// 0x8E09B0: the advancement's hit into the shape's list
inline void emitSweepHit(const AdvanceOut& out, f32 length, const Material* m, u32 sub, ShapeHits& hits) {
    ShapeHit h;
    h.point = out.onA;
    h.normal = out.normal;
    h.distance = out.t * length;
    h.material = m;
    h.subIndex = sub;
    hits.push_back(h);
}

template <class A, class B>
bool sweepConvex(Vec3 dir, f32 length, const A& a, f32 rA, const Material* m, const B& b, f32 rB, ShapeHits* hits) {
    const V4 vB{dir.x * length, dir.y * length, dir.z * length, 0.0f};
    AdvanceOut out;
    if (!conservativeAdvance(a, rA, V4{}, b, rB, vB, hits != nullptr, 32, out)) return false;
    if (hits) emitSweepHit(out, length, m, ~0u, *hits);

    return true;
}

}  // namespace LyN::MotionLibrary
