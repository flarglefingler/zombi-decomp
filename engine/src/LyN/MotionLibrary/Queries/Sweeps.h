#pragma once

#include <bit>
#include <vector>

#include "MotionLibrary/Queries/query_record.h"
#include "MotionLibrary/Math.h"
#include "MotionLibrary/Collision/Gjk.h"
#include "Gear/Types.h"

// Sweeps (header): AdvanceOut, CcdPass.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   sweep_shapes.h                    (no class of its own)
//   sweep_convex.h                    (no class of its own)
//   conservative_advance.h            AdvanceOut
//   CcdPass.h                         CcdPass

namespace LyN::MotionLibrary {

class Shape;
class ShapeMesh;
class RigidBody;
class World;
struct Constraint;
struct ContactQuery;

// A sweep against one shape, in the shape's frame (docs/formats/motion_library.md 9.3): the
// dispatch on the shape's type to its pair routine (MotionLibrary/Queries/Sweeps.h for the convex
// shapes, MotionLibrary/Queries/Sweeps.cpp for a triangle mesh). The hits go into `hits` (cleared
// first); without a list it's the any-hit test. The flags' 0x4 (every triangle of a mesh,
// 0x8C3250 / 0x8C3BF0) isn't transcribed: the engine's queries leave the flags 0; library type 7
// (0x8BECF0 / 0x8C0760, 0x8C7010 ...) has no shape in the data.
// 0x8C6AF0: a sphere of `radius` at `centre` swept along the record's sphere descriptor
bool sweepSphereShape(const QueryRecord& q, const Shape& s, V4 centre, f32 radius, ShapeHits* hits);

// 0x8C6D50: a capsule (its axis' ends p0, p1 and its radius) swept along the record's capsule
// descriptor
bool sweepCapsuleShape(const QueryRecord& q, const Shape& s, V4 p0, V4 p1, f32 radius, ShapeHits* hits);

// 0x8C5230 / 0x8C5D10: the same against a triangle mesh (its nearest triangle's hit)
bool sweepSphereMesh(const QueryRecord& q, const ShapeMesh& m, V4 centre, f32 radius, ShapeHits* hits);
bool sweepCapsuleMesh(const QueryRecord& q, const ShapeMesh& m, V4 p0, V4 p1, f32 radius, ShapeHits* hits);

// The sweeps' conservative advancement (docs/formats/motion_library.md 9.3), one routine per pair
// of GJK sides with the same body: 0x8C9130 sphere–sphere, 0x8C7FC0 sphere–box, 0x8CA230
// sphere–capsule, 0x8C89C0 sphere–hull, 0x8CA950 sphere–triangle, 0x8C9790 capsule–sphere,
// 0x8C82E0 capsule–box, 0x8C9B10 capsule–capsule, 0x8C8D50 capsule–hull, 0x8CAD10
// capsule–triangle. A (the shape, radius rA, velocity vA) and B (the swept sphere's centre or
// capsule's segment, radius rB, velocity vB: the sweep's delta) at their GJK distance: within the
// radii and the 1 mm skin to start, no hit (the time 0); else, at most `maxIterations` steps: the
// unit direction n from B's closest point to A's, the closing speed n·(vB − vA) (no hit when not
// positive), the time advanced by (distance − radii − skin) / speed (no hit past 1, done when it
// grows less than 1.0000119 times), both sides moved there and their distance taken again (done at
// 0 or within the skin). The hit: the time, the normal −n, A's point its closest less rA·n, B's its
// closest plus rB·n. Every operation is a packed one, the sums (y + x) + z; the values are splats.
struct AdvanceOut {
    f32 t = 0;     // +0
    Vec3 onA;      // +4: A's surface point
    Vec3 onB;      // +0x10: B's
    Vec3 normal;   // +0x1C: from A to B
};

template <class A, class B>
bool conservativeAdvance(const A& a, f32 rA, V4 vA, const B& b, f32 rB, V4 vB, bool output, i32 maxIterations,
                         AdvanceOut& out) {
    const V4 skin = V4::splat(std::bit_cast<f32>(0x3A83126Fu));      // 0xCB28B0: 0.001
    const V4 growth = V4::splat(std::bit_cast<f32>(0x3F800064u));    // 0xCB28D0: 1.0000119
    const V4 one = V4::splat(1.0f);                                   // 0xD25210

    out.t = std::bit_cast<f32>(0x7F7FFFFFu);
    const V4 vrel = vB - vA;
    const V4 R = V4::splat(rA) + V4::splat(rB);
    V4 t{}, n{};
    GjkResult g = Gjk::distance(a, b, 16);
    const V4 Rs = skin + R;

    if (g.distance.x <= Rs.x) {  // (CMPLEPS, all four lanes: the splats agree)
        out.t = 0.0f;
        return false;
    }

    V4 onA = g.onA, onB = g.onB;
    if (Rs.x < g.distance.x) {
        A pa = a;
        B pb = b;
        bool done = false;

        for (i32 left = maxIterations; left-- != 0;) {
            onA = g.onA;
            onB = g.onB;
            const V4 d = onA - onB;
            const V4 dd = d * d;
            const V4 l2 = (dd.yyyy() + dd.xxxx()) + dd.zzzz();

            n = (one / sqrt4(l2)) * d;
            const V4 p = n * vrel;
            const V4 s = (p.yyyy() + p.xxxx()) + p.zzzz();
            if (s.x <= 0.0f) return false;  // separating
            const V4 tNew = (((g.distance - R) - skin) / s) + t;
            if (one.x < tNew.x) return false;  // beyond the sweep
            if (tNew.x < (growth * t).x) {     // converged: the hit at t
                done = true;
                break;
            }

            const V4 step = tNew - t;
            pa.move(vA * step);
            pb.move(step * vB);
            t = tNew;
            const GjkResult g2 = Gjk::distance(pa, pb, 16);
            if (g2.distance.x == 0.0f) {  // touching: the last closest points
                done = true;
                break;
            }

            g = g2;
            if (!(Rs.x < g.distance.x)) {  // within the skin: these closest points
                onA = g.onA;
                onB = g.onB;
                done = true;
                break;
            }
        }

        if (!done) {
            onA = g.onA;
            onB = g.onB;
        }
    }

    if (output) {
        out.t = t.x;
        const V4 nn = -n;
        out.normal = nn.xyz();
        const V4 m = -nn;
        out.onA = (onA - V4::splat(rA) * m).xyz();
        out.onB = (V4::splat(rB) * m + onB).xyz();
    }

    return true;
}

// A sweep against a convex shape (docs/formats/motion_library.md 9.3), one routine per pair of
// GJK sides: 0x8BC5D0 sphere–sphere, 0x8BB990 –box, 0x8BD400 –capsule, 0x8BC110 –hull (a swept
// sphere), 0x8BCB60, 0x8BBB60, 0x8BCE50, 0x8BC2E0 (a swept capsule). The shape A (still, radius
// rA) and the swept B (radius rB, moving by the record's direction × its length, the w lane
// cleared) by conservative advancement (32 iterations); a hit, when there's a list for it, at
// A's surface point with the normal from A to B, its distance the time × the length (0x8E09B0:
// sub-index −1). Without a list (the any-hit test) the first hit returns at once. The flags'
// 0x2 (a second, reverse cast from the sweep's end) isn't transcribed: the engine's queries leave
// the flags 0.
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

// The library's CCD pass in a world's solve (0x891B50: the context on the stack, 0x90E300, then
// 0x90F150 = 0x90E760 + the queries' run + 0x90E4F0, and after the islands' solve 0x90E700;
// docs/formats/motion_library.md 7): for each body of the world's CCD set that moves faster than
// 1e−2 m/s, each shape entry with the flag 0x10 that is small for the motion of this step is cast
// at the body's pose: a sphere, a capsule or a box (0x90E0F0, after the descriptor 0x87CD10) as a
// contact query along the velocity (MotionLibrary/Queries/ContactQueries.h), and each contact with another body
// becomes a CCD constraint (MotionLibrary/Joints/JointRows.h) in the entity's list (both bodies of one
// entity) or the world's, live for this step's solve alone.
class CcdPass {
public:
    CcdPass(World& world, f32 h) : world_(world), h_(h) {}

    // 0x90E760 and 0x90E4F0
    void run();

    // 0x90E760 for one body: the queries of its flagged shapes (entry flag 0x10) that are small for
    // the motion of a step of `h` (none when it moves slower than 1e-2 m/s), in entry order. The
    // checks against the exe (tools/motion_ccd_golden.py `pass`) call it on its own
    static std::vector<ContactQuery> casts(const RigidBody& body, f32 h);

    // 0x90E700: the constraints out of their lists (in the order they were made) and freed
    void removeConstraints();

private:
    World& world_;
    f32 h_;
    std::vector<Constraint*> made_;  // ctx +0xA1C / +0xA20
};

}  // namespace LyN::MotionLibrary
