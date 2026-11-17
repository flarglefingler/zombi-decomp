#pragma once

#include <bit>
#include <vector>

#include "MotionLibrary/Queries/query_record.h"
#include "MotionLibrary/Math.h"
#include "MotionLibrary/Collision/Gjk.h"
#include "Gear/Types.h"

// Sweeps (header): the library's swept-shape tests, a sphere or a capsule moved along a direction against one shape,
// and the CCD pass that casts a fast body's shapes.
//   - sweepSphereShape, sweepCapsuleShape, sweepSphereMesh, sweepCapsuleMesh: the sweep against one shape (Sweeps.cpp).
//   - conservativeAdvance and AdvanceOut: the time of impact of two GJK sides by conservative advancement; sweepConvex
//     and emitSweepHit: the sweep against a convex shape, built on it.
//   - CcdPass: the pass in a world's solve that makes a constraint of each contact a fast body's shapes find.
// Was: sweep_shapes.h, sweep_convex.h, conservative_advance.h (AdvanceOut), CcdPass.h (CcdPass).
// Specified in docs/formats/motion_library.md 9.3 (the sweeps) and 7 (the CCD pass).

namespace LyN::MotionLibrary {

class Shape;
class ShapeMesh;
class RigidBody;
class World;
struct Constraint;
struct ContactQuery;

// The conservative advancement's constants, shared by the convex sweeps (this header) and the mesh sweeps (Sweeps.cpp)
constexpr f32 kSweepSkinWidth = std::bit_cast<f32>(0x3A83126Fu);    // 0xCB28B0: 0.001 (the 1 mm skin)
constexpr f32 kSweepGrowthLimit = std::bit_cast<f32>(0x3F800064u);  // 0xCB28D0: 1.0000119
constexpr f32 kSweepNoTime = std::bit_cast<f32>(0x7F7FFFFFu);       // FLT_MAX: the time of no hit yet
constexpr i32 kSweepMaxIterations = 32;                             // the steps of one convex or triangle sweep
constexpr i32 kGjkMaxIterations = 16;                               // the iteration limit of each GJK distance walk
constexpr u32 kWholeShapeSubIndex = ~0u;  // 0x8E09B0: the sub-index −1 of a hit against a convex shape (no triangle)

// A sweep against one shape, in the shape's frame (docs/formats/motion_library.md 9.3): the
// dispatch on the shape's type to its pair routine (sweepConvex below for the convex
// shapes, MotionLibrary/Queries/Sweeps.cpp for a triangle mesh). The hits go into `hits` (cleared
// first); without a list it's the any-hit test. The flags' 0x4 (every triangle of a mesh,
// 0x8C3250 / 0x8C3BF0) isn't transcribed: the engine's queries leave the flags 0; library type 7
// (0x8BECF0 / 0x8C0760, 0x8C7010 ...) has no shape in the data.
// 0x8C6AF0: a sphere of `radius` at `centre` swept along the record's sphere descriptor
bool sweepSphereShape(const QueryRecord& record, const Shape& shape, V4 centre, f32 radius, ShapeHits* hits);

// 0x8C6D50: a capsule (its axis' ends p0, p1 and its radius) swept along the record's capsule
// descriptor
bool sweepCapsuleShape(const QueryRecord& record, const Shape& shape, V4 p0, V4 p1, f32 radius, ShapeHits* hits);

// 0x8C5230 / 0x8C5D10: the same against a triangle mesh (its nearest triangle's hit)
bool sweepSphereMesh(const QueryRecord& record, const ShapeMesh& mesh, V4 centre, f32 radius, ShapeHits* hits);
bool sweepCapsuleMesh(const QueryRecord& record, const ShapeMesh& mesh, V4 p0, V4 p1, f32 radius, ShapeHits* hits);

// What the conservative advancement answers when it hits (see conservativeAdvance)
struct AdvanceOut {
    f32 t = 0;    // +0
    Vec3 onA;     // +4: A's surface point
    Vec3 onB;     // +0x10: B's
    Vec3 normal;  // +0x1C: from A to B
};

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
// (In the code: sideA / radiusA / velocityA are A, sideB / radiusB / velocityB are B, `direction` is n.)
template <class SideA, class SideB>
bool conservativeAdvance(const SideA& sideA, f32 radiusA, V4 velocityA, const SideB& sideB, f32 radiusB, V4 velocityB,
                         bool output, i32 maxIterations, AdvanceOut& result) {
    const V4 skin = V4::splat(kSweepSkinWidth);
    const V4 growth = V4::splat(kSweepGrowthLimit);
    const V4 one = V4::splat(1.0f);  // 0xD25210

    result.t = kSweepNoTime;
    const V4 relativeVelocity = velocityB - velocityA;
    const V4 radiiSum = V4::splat(radiusA) + V4::splat(radiusB);
    V4 time{};
    V4 direction{};
    GjkResult closest = Gjk::distance(sideA, sideB, kGjkMaxIterations);
    const V4 radiiAndSkin = skin + radiiSum;

    if (closest.distance.x <= radiiAndSkin.x) {  // (CMPLEPS, all four lanes: the splats agree)
        result.t = 0.0f;
        return false;
    }

    V4 pointOnA = closest.onA;
    V4 pointOnB = closest.onB;
    if (radiiAndSkin.x < closest.distance.x) {
        SideA movedA = sideA;
        SideB movedB = sideB;
        bool done = false;

        for (i32 iterationsLeft = maxIterations; iterationsLeft-- != 0;) {
            pointOnA = closest.onA;
            pointOnB = closest.onB;
            const V4 offset = pointOnA - pointOnB;
            const V4 offsetSquared = offset * offset;
            const V4 lengthSquared = (offsetSquared.yyyy() + offsetSquared.xxxx()) + offsetSquared.zzzz();

            direction = (one / sqrt4(lengthSquared)) * offset;
            const V4 closingTerms = direction * relativeVelocity;
            const V4 closingSpeed = (closingTerms.yyyy() + closingTerms.xxxx()) + closingTerms.zzzz();
            if (closingSpeed.x <= 0.0f) return false;  // separating

            const V4 timeNext = (((closest.distance - radiiSum) - skin) / closingSpeed) + time;
            if (one.x < timeNext.x) return false;  // beyond the sweep
            if (timeNext.x < (growth * time).x) {  // converged: the hit at t
                done = true;
                break;
            }

            const V4 timeStep = timeNext - time;
            movedA.move(velocityA * timeStep);
            movedB.move(timeStep * velocityB);
            time = timeNext;
            const GjkResult closestAfter = Gjk::distance(movedA, movedB, kGjkMaxIterations);
            if (closestAfter.distance.x == 0.0f) {  // touching: the last closest points
                done = true;
                break;
            }

            closest = closestAfter;
            if (!(radiiAndSkin.x < closest.distance.x)) {  // within the skin: these closest points
                pointOnA = closest.onA;
                pointOnB = closest.onB;
                done = true;
                break;
            }
        }

        if (!done) {
            pointOnA = closest.onA;
            pointOnB = closest.onB;
        }
    }

    if (output) {
        result.t = time.x;
        const V4 normal = -direction;
        result.normal = normal.xyz();
        const V4 towardB = -normal;
        result.onA = (pointOnA - V4::splat(radiusA) * towardB).xyz();
        result.onB = (V4::splat(radiusB) * towardB + pointOnB).xyz();
    }

    return true;
}

// 0x8E09B0: the advancement's hit into the shape's list
inline void emitSweepHit(const AdvanceOut& advance, f32 length, const Material* material, u32 subIndex,
                         ShapeHits& hits) {
    ShapeHit hit;
    hit.point = advance.onA;
    hit.normal = advance.normal;
    hit.distance = advance.t * length;
    hit.material = material;
    hit.subIndex = subIndex;
    hits.push_back(hit);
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
template <class SideA, class SideB>
bool sweepConvex(Vec3 direction, f32 length, const SideA& sideA, f32 radiusA, const Material* material,
                 const SideB& sideB, f32 radiusB, ShapeHits* hits) {
    const V4 velocityB{direction.x * length, direction.y * length, direction.z * length, 0.0f};
    AdvanceOut advance;
    if (!conservativeAdvance(sideA, radiusA, V4{}, sideB, radiusB, velocityB, hits != nullptr, kSweepMaxIterations,
                             advance))
        return false;
    if (hits) emitSweepHit(advance, length, material, kWholeShapeSubIndex, *hits);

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
    CcdPass(World& world, f32 stepTime) : world_(world), stepTime_(stepTime) {}

    // 0x90E760 and 0x90E4F0
    void run();

    // 0x90E760 for one body: the queries of its flagged shapes (entry flag 0x10) that are small for
    // the motion of a step of `stepTime` (none when it moves slower than 1e-2 m/s), in entry order. The
    // checks against the exe (tools/motion_ccd_golden.py `pass`) call it on its own
    static std::vector<ContactQuery> casts(const RigidBody& body, f32 stepTime);

    // 0x90E700: the constraints out of their lists (in the order they were made) and freed
    void removeConstraints();

private:
    World& world_;
    f32 stepTime_;
    std::vector<Constraint*> made_;  // ctx +0xA1C / +0xA20
};

}  // namespace LyN::MotionLibrary
