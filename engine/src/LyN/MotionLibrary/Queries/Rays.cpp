#include "MotionLibrary/Queries/Rays.h"

#include <cmath>
#include <algorithm>

#include "MotionLibrary/Shapes/Shapes.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Queries/ContactMeshQueries.h"
#include "MotionLibrary/Shapes/ShapeMesh.h"

// Rays (source): the ray casts of the shapes. Each shape answers two questions about a ray: castRay (where does it
// hit, and with which normal, material and sub-index) and anyRayHit (does it hit at all). The parts are in this order:
// the box (slab test), the capsule (end spheres and the cylinder between them), the convex hull (Cyrus-Beck clip
// against its face planes), the triangle mesh (the tree's walk and a Moller-Trumbore test per triangle), the helper
// bringRayNear that the sphere's and the capsule's casts start with, and the sphere (the analytic crossing). Every
// routine is a scalar transcription of the exe's SSE code, in its order of operations.
// Was: ray_box.cpp, ray_capsule.cpp, ray_hull.cpp, ray_mesh.cpp, ray_near.cpp, ray_sphere.cpp.
// Specified in docs/formats/motion_library.md 9.3.

namespace LyN::MotionLibrary {

namespace {

// The slab test's epsilon is the box's largest half extent times two times this (0x8EDB47: 1e-5)
constexpr f32 kSlabEpsilonScale = 1e-05f;

// The direction nudged off zero by the epsilon times this, so that 1 / direction is finite (0x8EDB47)
constexpr f32 kDirectionNudgeScale = 1e-15f;

// The capsule's epsilon (the cylinder's parallel test and the margin of its ends) is its extent times this (vt+0x40
// of the capsule, 0x8798E0, × 1e-5)
constexpr f32 kCapsuleEpsilonScale = 1e-05f;

// The triangle test's barycentric slack: the triangle's +0x54 (0x3727C5AC, 1e-5)
constexpr f32 kBarycentricSlack = 1e-05f;

// bringRayNear works on a ray only when its origin is at least this many extents from the shape's centre (0x8EF8B0,
// 0x8EF1D0)
constexpr f32 kNearFactor = 10.0f;

}  // namespace

// The box's ray casts (vt+0xC 0x8EDAF0, vt+0x10 0x8ED550; docs/formats/motion_library.md 9.3):
// slabs, the direction nudged by a tiny epsilon off zero, an axis the ray runs (nearly) parallel
// to tested against its slab first. A ray starting inside doesn't hit (the flags' 0x2, the exit,
// isn't transcribed: the engine's queries leave the flags 0). Scalar SSE, in the exe's order; each
// comparison keeps its COMISS / jump's sense (a NaN takes the branch an unordered compare takes).
namespace {

// The slabs both casts share (0x8EDB47..0x8EDF92 / 0x8ED5A6..0x8ED9E9): false when the ray misses
struct Slabs {
    f32 epsilon = 0;  // [ebp-0x30]
    f32 slackX = 0;   // the epsilon less |direction.x|, 0 or more when the ray is (nearly) parallel: [ebp-0xc]
    f32 slackY = 0;   // [ebp-0x14]
    f32 slackZ = 0;   // [ebp-0x18]
    f32 spanX = 0;    // l − u per axis (the lower plane's distance − the upper plane's): [ebp-0x20]
    f32 spanY = 0;    // [ebp-0x40]
    f32 spanZ = 0;    // [ebp-0x24]
    f32 nearX = 0;    // the entries, clamped at 0
    f32 nearY = 0;
    f32 nearZ = 0;
    f32 farX = 0;  // the exits, clamped at the length
    f32 farY = 0;
    f32 farZ = 0;
    f32 enterDistance = 0;  // the latest entry over the axes
    f32 exitDistance = 0;   // the earliest exit over the axes

    bool run(const Vec3& halfExtents, const QueryRecord& query) {
        const Vec3 origin = query.ray.origin;
        const Vec3 dir = query.ray.dir;

        // the extent's largest half (y against x, then z) sets the epsilons
        f32 largestXY = halfExtents.y;
        if (!(halfExtents.y - halfExtents.x >= 0.0f)) largestXY = halfExtents.x;

        f32 largest = halfExtents.z;
        if (!(halfExtents.z - largestXY >= 0.0f)) largest = largestXY;

        epsilon = (largest * 2.0f) * kSlabEpsilonScale;
        const f32 nudge = epsilon * kDirectionNudgeScale;
        slackX = epsilon - std::fabs(dir.x);
        slackY = epsilon - std::fabs(dir.y);
        slackZ = epsilon - std::fabs(dir.z);

        if (!(0.0f > slackX && 0.0f > slackY && 0.0f > slackZ)) {
            // an axis the ray is parallel to: outside its slab, no hit
            const f32 belowX = -origin.x - halfExtents.x >= 0.0f ? slackX : -1.0f;
            const f32 belowY = -origin.y - halfExtents.y >= 0.0f ? slackY : -1.0f;
            const f32 belowZ = -origin.z - halfExtents.z >= 0.0f ? slackZ : -1.0f;

            if (!(0.0f > belowX) || !(0.0f > belowY) || !(0.0f > belowZ)) return false;

            const f32 aboveX = origin.x - halfExtents.x >= 0.0f ? slackX : -1.0f;
            const f32 aboveY = origin.y - halfExtents.y >= 0.0f ? slackY : -1.0f;
            const f32 aboveZ = origin.z - halfExtents.z >= 0.0f ? slackZ : -1.0f;

            if (!(0.0f > aboveX) || !(0.0f > aboveY) || !(0.0f > aboveZ)) return false;
        }

        const f32 inverseX = 1.0f / (dir.x + nudge);
        const f32 inverseY = 1.0f / (dir.y + nudge);
        const f32 inverseZ = 1.0f / (dir.z + nudge);

        const f32 lowerX = (-halfExtents.x - origin.x) * inverseX;
        const f32 lowerY = (-halfExtents.y - origin.y) * inverseY;
        const f32 lowerZ = (-halfExtents.z - origin.z) * inverseZ;

        const f32 upperX = (halfExtents.x - origin.x) * inverseX;
        const f32 upperY = (halfExtents.y - origin.y) * inverseY;
        const f32 upperZ = (halfExtents.z - origin.z) * inverseZ;

        spanX = lowerX - upperX;
        spanY = lowerY - upperY;
        spanZ = lowerZ - upperZ;

        nearX = spanX >= 0.0f ? upperX : lowerX;
        nearY = spanY >= 0.0f ? upperY : lowerY;
        nearZ = spanZ >= 0.0f ? upperZ : lowerZ;
        farX = spanX >= 0.0f ? lowerX : upperX;
        farY = spanY >= 0.0f ? lowerY : upperY;
        farZ = spanZ >= 0.0f ? lowerZ : upperZ;

        const f32 length = query.ray.length;
        if (!(nearZ >= 0.0f)) nearZ = 0.0f;
        if (!(nearY >= 0.0f)) nearY = 0.0f;
        if (!(nearX >= 0.0f)) nearX = 0.0f;
        if (farZ - length >= 0.0f) farZ = length;
        if (farY - length >= 0.0f) farY = length;
        if (farX - length >= 0.0f) farX = length;

        enterDistance = nearY - nearX >= 0.0f ? nearY : nearX;
        if (nearZ - enterDistance >= 0.0f) enterDistance = nearZ;
        exitDistance = farY - farX >= 0.0f ? farX : farY;
        if (!(farZ - exitDistance >= 0.0f)) exitDistance = farZ;

        // apart, unless the direction is (nearly) zero on every axis
        if (!(exitDistance - enterDistance >= 0.0f) && (!(slackX >= 0.0f) || !(slackY >= 0.0f) || !(slackZ >= 0.0f))) {
            return false;
        }

        return true;
    }
};

bool startsInside(const Vec3& halfExtents, const QueryRecord& query) {
    const Vec3 origin = query.ray.origin;

    return !(query.flags & kQueryFlagExits) && halfExtents.x > std::fabs(origin.x) &&
           halfExtents.y > std::fabs(origin.y) && halfExtents.z > std::fabs(origin.z);
}

}  // namespace

bool ShapeBox::castRay(const QueryRecord& query, ShapeHits& hits) const {
    // 0x8EDAF0
    if (startsInside(halfExtents, query)) return false;

    Slabs slabs;
    if (!slabs.run(halfExtents, query)) return false;

    // an entry ahead on an axis the ray isn't parallel to: the entering hit
    const f32 entryAheadX = slabs.nearX - slabs.epsilon >= 0.0f ? slabs.slackX : 1.0f;
    const f32 entryAheadY = slabs.nearY - slabs.epsilon >= 0.0f ? slabs.slackY : 1.0f;
    const f32 entryAheadZ = slabs.nearZ - slabs.epsilon >= 0.0f ? slabs.slackZ : 1.0f;
    const f32 enterLessEpsilon = slabs.enterDistance - slabs.epsilon;

    hits.clear();

    if (!(entryAheadX >= 0.0f) || !(entryAheadY >= 0.0f) || !(entryAheadZ >= 0.0f)) {
        // 0x8EE025
        const Vec3 origin = query.ray.origin;
        const Vec3 dir = query.ray.dir;
        const Vec3 point{origin.x + dir.x * slabs.enterDistance, dir.y * slabs.enterDistance + origin.y,
                         origin.z + dir.z * slabs.enterDistance};
        ShapeHit hit;

        hit.distance = slabs.enterDistance;

        // the faces whose entry is the hit's (within the epsilon), signed against the direction
        f32 normalX = slabs.spanX >= 0.0f ? 1.0f : -1.0f;
        f32 normalY = slabs.spanY >= 0.0f ? 1.0f : -1.0f;
        f32 normalZ = slabs.spanZ >= 0.0f ? 1.0f : -1.0f;

        if (!(slabs.nearX - enterLessEpsilon >= 0.0f)) normalX = 0.0f;
        if (!(slabs.nearY - enterLessEpsilon >= 0.0f)) normalY = 0.0f;
        if (!(slabs.nearZ - enterLessEpsilon >= 0.0f)) normalZ = 0.0f;

        const f32 inverseLength = 1.0f / std::sqrt((normalY * normalY + normalX * normalX) + normalZ * normalZ);

        hit.normal = {normalX * inverseLength, normalY * inverseLength, normalZ * inverseLength};
        hit.point = point;
        hit.material = hitMaterial();
        hit.subIndex = kNoSubIndex;
        hits.push_back(hit);
    }

    // (the exit, with the flags' 0x2: 0x8EE1BF)
    return !hits.empty();
}

bool ShapeBox::anyRayHit(const QueryRecord& query) const {
    // 0x8ED550
    if (startsInside(halfExtents, query)) return false;

    Slabs slabs;
    if (!slabs.run(halfExtents, query)) return false;

    // the exit before the end on an axis the ray isn't parallel to
    const f32 lengthLessEpsilon = query.ray.length - slabs.epsilon;
    const f32 exitBeforeEndX = slabs.farX - lengthLessEpsilon >= 0.0f ? 1.0f : slabs.slackX;
    const f32 exitBeforeEndY = slabs.farY - lengthLessEpsilon >= 0.0f ? 1.0f : slabs.slackY;
    const f32 exitBeforeEndZ = slabs.farZ - lengthLessEpsilon >= 0.0f ? 1.0f : slabs.slackZ;

    if (!(exitBeforeEndX >= 0.0f) || !(exitBeforeEndY >= 0.0f) || !(exitBeforeEndZ >= 0.0f)) return true;

    // or the entry ahead (as the cast's)
    const f32 entryAheadX = slabs.nearX - slabs.epsilon >= 0.0f ? slabs.slackX : 1.0f;
    const f32 entryAheadY = slabs.nearY - slabs.epsilon >= 0.0f ? slabs.slackY : 1.0f;
    const f32 entryAheadZ = slabs.nearZ - slabs.epsilon >= 0.0f ? slabs.slackZ : 1.0f;

    return !(entryAheadX >= 0.0f) || !(entryAheadY >= 0.0f) || !(entryAheadZ >= 0.0f);
}

// The capsule's ray casts (vt+0xC 0x8EE890, vt+0x10 0x8EE550; docs/formats/motion_library.md
// 9.3), the axis along local Y from (0, −h, 0) to (0, h, 0). The cast brings the ray near first
// (0x8EF1D0), then tests the end sphere it meets first (0x8EEE50: the top one when the ray runs
// down), the cylinder (the segment against the infinite cylinder, its ends cut at the axis'
// ends; the hit kept within h plus an epsilon of the middle), and the other end sphere when
// neither gave a hit; a ray starting inside doesn't hit. The any-hit test is the distance
// between the ray's segment and the axis against the radius (the closest points of two
// segments). The flags' 0x2 (the hits from inside and the exits: the extraction's push ray, mask 0x20000) adds the
// exit of the ray from each end sphere and from the cylinder, and lets a ray that starts inside cast.
namespace {

// 0x8EEE50: the end sphere at y = h (`top`) or −h, its entering hit when it lies beyond the
// cylinder and, with the flags' 0x2 (`wantsExits`), its exit hit too. `distanceOffset` is what bringRayNear moved the
// ray's origin, added back to the hit's distance. The ray's origin relative to the sphere's centre gives `closing` (the
// direction against it) and `powerOfOrigin` (its squared distance less the squared radius): the quadratic's two
// coefficients.
void capHit(const ShapeCapsule& capsule, const RayDescriptor& ray, ShapeHits& hits, bool top, bool wantsExits,
            f32 distanceOffset) {
    const f32 halfLength = capsule.halfLength;
    const f32 centreY = top ? halfLength : -halfLength;
    const Vec3 origin = ray.origin;
    const Vec3 dir = ray.dir;
    const f32 originY = origin.y - centreY;
    const f32 closing = (dir.x * origin.x + dir.y * originY) + dir.z * origin.z;
    const f32 powerOfOrigin =
        ((originY * originY + origin.x * origin.x) + origin.z * origin.z) - capsule.radius * capsule.radius;

    if (powerOfOrigin > 0.0f && closing > 0.0f) return;

    const f32 discriminant = closing * closing - powerOfOrigin;
    if (0.0f > discriminant) return;

    const f32 root = std::sqrt(discriminant);
    const f32 t = -closing - root;
    if (t > ray.length) return;

    const f32 inverseRadius = 1.0f / capsule.radius;

    // The hit on the end sphere's side of the cylinder: the point `distance` along the ray, kept when it lies beyond
    // the cylinder's end on this side
    const auto push = [&](f32 distance) {
        const Vec3 point{origin.x + dir.x * distance, origin.y + dir.y * distance, origin.z + dir.z * distance};
        const bool beyond = top ? point.y >= halfLength : -halfLength >= point.y;
        if (!beyond) return false;

        ShapeHit hit;
        hit.distance = distance + distanceOffset;
        hit.normal = {point.x * inverseRadius, (point.y - centreY) * inverseRadius, point.z * inverseRadius};
        hit.point = point;
        hit.material = capsule.hitMaterial();
        hit.subIndex = kNoSubIndex;
        hits.push_back(hit);

        return true;
    };

    if (t >= 0.0f) {
        const f32 pointY = origin.y + dir.y * t;
        if (push(t) && discriminant == 0.0f) {
            // A grazing hit: at the cylinder's own end it is the cylinder's; with the exits it is listed twice
            // (0x8EF026: the list's count made 2, the first hit copied over)
            if (pointY == halfLength && top) return;
            if (pointY == -halfLength && !top) return;
            if (wantsExits) {
                hits.resize(2);
                hits[1] = hits[0];

                return;
            }
        }
    }

    // 0x8EF094: the exit at s − b, within the ray's length
    const f32 exitDistance = root - closing;
    if (wantsExits && exitDistance >= 0.0f && exitDistance <= ray.length) push(exitDistance);
}

}  // namespace

// One routine of the exe (0x8EE890), kept whole: its steps share ~25 floats and the order of the float operations is
// the exe's (the unit is built with -ffp-contract=off), so it is not cut into helpers.
bool ShapeCapsule::castRay(const QueryRecord& query, ShapeHits& hits) const {
    // 0x8EE890, in its order
    hits.clear();
    const bool wantsExits = (query.flags >> 1) & 1;  // the flags' 0x2 (kQueryFlagExits)
    RayDescriptor nearRay;
    const f32 distanceOffset = bringRayNear(query.ray, (radius + halfLength) * 2.0f, nearRay);
    const Vec3 origin = nearRay.origin;
    const Vec3 dir = nearRay.dir;
    const f32 axisHalf = halfLength;

    if (!wantsExits) {
        // starting inside: no hit
        f32 pastAxisY = std::fabs(origin.y) - axisHalf;
        if (-pastAxisY >= 0.0f) pastAxisY = 0.0f;
        if (radius * radius >= (pastAxisY * pastAxisY + origin.x * origin.x) + origin.z * origin.z) return false;
    }

    const u32 hitsNeeded = wantsExits ? 2u : 1u;
    const bool topFirst = 0.0f > dir.y;
    capHit(*this, nearRay, hits, topFirst, wantsExits, distanceOffset);
    if (hits.size() == hitsNeeded) return true;

    // the cylinder: p = (0, h, 0) to q = (0, −h, 0), the segment from o along d·L. Legend: `axisDeltaY` is q − p (its
    // y), `originFromTopY` the origin less p (its y), `originAlongAxis` (m·n of the quadratic's setup) and
    // `segmentAlongAxis` (d·n) the two against the axis, `axisLengthSquared` the axis' squared length, `quadraticA`,
    // `quadraticB` and `quadraticC` the quadratic's coefficients (scaled by the axis' squared length)
    const f32 rayLength = nearRay.length;
    const f32 originFromTopY = origin.y - axisHalf;
    const f32 axisDeltaY = axisHalf * -2.0f;
    const f32 segmentX = dir.x * rayLength;
    const f32 segmentZ = dir.z * rayLength;
    const f32 segmentY = dir.y * rayLength;
    const f32 originAlongAxis = (originFromTopY * axisDeltaY + origin.x * 0.0f) + origin.z * 0.0f;
    const f32 segmentAlongAxis = (segmentY * axisDeltaY + segmentX * 0.0f) + segmentZ * 0.0f;
    const f32 axisLengthSquared = axisDeltaY * axisDeltaY;
    bool cylinderCandidate = true;

    if (0.0f > originAlongAxis && 0.0f > segmentAlongAxis + originAlongAxis) cylinderCandidate = false;
    if (cylinderCandidate && originAlongAxis > axisLengthSquared &&
        segmentAlongAxis + originAlongAxis > axisLengthSquared)
        cylinderCandidate = false;

    if (cylinderCandidate) {
        const f32 segmentLengthSquared = (segmentY * segmentY + segmentX * segmentX) + segmentZ * segmentZ;
        const f32 quadraticA = segmentLengthSquared * axisLengthSquared - segmentAlongAxis * segmentAlongAxis;
        const f32 originLengthSquared = (originFromTopY * originFromTopY + origin.x * origin.x) + origin.z * origin.z;
        const f32 quadraticC =
            (originLengthSquared - radius * radius) * axisLengthSquared - originAlongAxis * originAlongAxis;
        const f32 epsilon = ((radius + halfLength) * 2.0f) * kCapsuleEpsilonScale;  // vt+0x40 (0x8798E0) × 1e−5

        if (!(std::fabs(quadraticA) >= epsilon)) {
            // parallel to the axis: outside the cylinder, no hit (and no second cap: 0x8EEDEB)
            if (quadraticC > 0.0f) return false;
        } else {
            const f32 segmentDotOrigin = (segmentY * originFromTopY + segmentX * origin.x) + segmentZ * origin.z;
            const f32 quadraticB = segmentDotOrigin * axisLengthSquared - segmentAlongAxis * originAlongAxis;
            const f32 discriminant = quadraticB * quadraticB - quadraticC * quadraticA;

            if (0.0f > discriminant) return false;  // (0x8EEB82: no second cap either)

            const f32 root = std::sqrt(discriminant);
            const f32 inverseA = 1.0f / quadraticA;
            const f32 t = (-quadraticB - root) * inverseA;

            if (t >= 0.0f && 1.0f >= t) {
                const f32 distanceAlongRay = rayLength * t;
                const Vec3 point{origin.x + dir.x * distanceAlongRay, origin.y + dir.y * distanceAlongRay,
                                 origin.z + dir.z * distanceAlongRay};

                if (axisHalf + epsilon > std::fabs(point.y)) {
                    ShapeHit hit;
                    hit.distance = distanceAlongRay + distanceOffset;
                    const f32 inverseRadius = 1.0f / radius;
                    hit.normal = {inverseRadius * point.x, inverseRadius * 0.0f, inverseRadius * point.z};
                    hit.point = point;
                    hit.material = hitMaterial();
                    hit.subIndex = kNoSubIndex;
                    hits.push_back(hit);
                }
            }

            // 0x8EECD8: with the flags' 0x2 the exit root, (root − b) / a, in the ray's length and between the cylinder's
            // ends (no epsilon here)
            const f32 exitT = (root - quadraticB) * inverseA;

            if (wantsExits && exitT >= 0.0f && 1.0f >= exitT) {
                const f32 distanceAlongRay = rayLength * exitT;
                const Vec3 point{origin.x + dir.x * distanceAlongRay, origin.y + dir.y * distanceAlongRay,
                                 origin.z + dir.z * distanceAlongRay};

                if (axisHalf > std::fabs(point.y)) {
                    ShapeHit hit;
                    hit.distance = distanceAlongRay + distanceOffset;
                    const f32 inverseRadius = 1.0f / radius;
                    hit.normal = {inverseRadius * point.x, inverseRadius * 0.0f, inverseRadius * point.z};
                    hit.point = point;
                    hit.material = hitMaterial();
                    hit.subIndex = kNoSubIndex;
                    hits.push_back(hit);
                }
            }
        }
    }

    if (hits.size() == hitsNeeded) return true;

    capHit(*this, nearRay, hits, !topFirst, wantsExits, distanceOffset);
    return !hits.empty();
}

// One routine of the exe (0x8EE550), kept whole for the same reason as castRay.
bool ShapeCapsule::anyRayHit(const QueryRecord& query) const {
    // 0x8EE550, in its order: the closest points of the axis (u, from (0, −h, 0) along (0, 2h, 0))
    // and the ray's segment (v), as Sunday's segment–segment distance with w = the axis' start −
    // the ray's origin
    RayDescriptor nearRay;
    bringRayNear(query.ray, (radius + halfLength) * 2.0f, nearRay);
    const Vec3 origin = nearRay.origin;
    const Vec3 dir = nearRay.dir;
    const f32 axisHalf = halfLength;

    if (!(query.flags & kQueryFlagExits)) {
        f32 pastAxisY = std::fabs(origin.y) - axisHalf;
        if (-pastAxisY >= 0.0f) pastAxisY = 0.0f;
        if (radius * radius >= (origin.x * origin.x + pastAxisY * pastAxisY) + origin.z * origin.z) return false;
    }

    const f32 rayLength = nearRay.length;
    const f32 segmentX = dir.x * rayLength;
    const f32 segmentY = dir.y * rayLength;
    const f32 segmentZ = dir.z * rayLength;
    const f32 axisLength = axisHalf * 2.0f;
    const f32 startOffsetX = -origin.x;
    const f32 startOffsetY = -axisHalf - origin.y;
    const f32 startOffsetZ = -origin.z;
    const f32 axisDotAxis = axisLength * axisLength;                                                // u·u
    const f32 axisDotSegment = (segmentY * axisLength + segmentX * 0.0f) + segmentZ * 0.0f;         // u·v
    const f32 segmentDotSegment = (segmentY * segmentY + segmentX * segmentX) + segmentZ * segmentZ;  // v·v
    const f32 axisDotStart = (startOffsetY * axisLength + startOffsetX * 0.0f) + startOffsetZ * 0.0f;  // u·w
    const f32 segmentDotStart = (startOffsetY * segmentY + startOffsetX * segmentX) + startOffsetZ * segmentZ;  // v·w
    const f32 denominator = segmentDotSegment * axisDotAxis - axisDotSegment * axisDotSegment;
    f32 axisNumerator;
    f32 axisDenominator;
    f32 segmentNumerator;
    f32 segmentDenominator;

    if (denominator == 0.0f) {
        axisNumerator = 0.0f;
        axisDenominator = segmentDotSegment;
        segmentNumerator = segmentDotStart;
        segmentDenominator = segmentDotSegment;
    } else {
        axisNumerator = segmentDotStart * axisDotSegment - axisDotStart * segmentDotSegment;
        segmentNumerator = segmentDotStart * axisDotAxis - axisDotStart * axisDotSegment;
        axisDenominator = denominator;
        segmentDenominator = denominator;

        if (0.0f > axisNumerator) {
            axisNumerator = 0.0f;
            segmentNumerator = segmentDotStart;
            segmentDenominator = segmentDotSegment;
        } else if (axisNumerator > denominator) {
            axisNumerator = denominator;
            segmentNumerator = segmentDotStart + axisDotSegment;
            segmentDenominator = segmentDotSegment;
        }
    }

    f32 axisParameter;
    f32 segmentParameter;
    if (0.0f > segmentNumerator) {
        segmentParameter = 0.0f;
        const f32 negatedAxisDotStart = -axisDotStart;
        if (0.0f > negatedAxisDotStart)
            axisParameter = 0.0f;
        else if (negatedAxisDotStart > axisDotAxis)
            axisParameter = 1.0f;
        else
            axisParameter = -(axisDotStart / axisDotAxis);
    } else if (segmentNumerator > segmentDenominator) {
        segmentParameter = 1.0f;
        const f32 shiftedAxisDot = axisDotSegment - axisDotStart;
        if (0.0f > shiftedAxisDot)
            axisParameter = 0.0f;
        else if (shiftedAxisDot > axisDotAxis)
            axisParameter = 1.0f;
        else
            axisParameter = shiftedAxisDot / axisDotAxis;
    } else {
        segmentParameter = segmentNumerator / segmentDenominator;
        axisParameter = axisNumerator / axisDenominator;
    }

    const f32 closestDeltaY = (startOffsetY + axisLength * axisParameter) - segmentY * segmentParameter;
    const f32 closestDeltaZ = (startOffsetZ + axisParameter * 0.0f) - segmentZ * segmentParameter;
    const f32 closestDeltaX = (startOffsetX + axisParameter * 0.0f) - segmentX * segmentParameter;

    return radius * radius >=
           (closestDeltaY * closestDeltaY + closestDeltaX * closestDeltaX) + closestDeltaZ * closestDeltaZ;
}

// The convex hull's ray casts (vt+0xC 0x8F6AE0, vt+0x10 0x8F6960; docs/formats/motion_library.md
// 9.3): Cyrus–Beck against its distinct face planes (+0xA8), in fractions of the ray's length; an
// entering hit needs a fraction above 0 (a ray starting inside doesn't hit), its sub-index the
// face. The flags' 0x2 (the exit) isn't transcribed: the engine's queries leave them 0.
namespace {

// The clip both casts share: false when the ray leaves the hull before it enters it, or runs
// parallel outside a face's plane
struct Clip {
    f32 enterFraction = 0.0f;
    f32 exitFraction = 1.0f;
    Vec3 enterNormal;
    u32 enterFace = kNoSubIndex;

    bool run(const std::vector<FacePlane>& planes, const RayDescriptor& ray, bool recordFaces) {
        const Vec3 origin = ray.origin;
        const Vec3 delta{ray.dir.x * ray.length, ray.dir.y * ray.length, ray.dir.z * ray.length};

        for (u32 i = 0; i < planes.size(); i++) {
            const Vec3 normal = planes[i].normal;
            const Vec3 pointOnPlane = planes[i].point;
            const f32 denominator = (normal.y * delta.y + normal.x * delta.x) + normal.z * delta.z;
            const f32 numerator =
                ((pointOnPlane.y * normal.y + pointOnPlane.x * normal.x) + pointOnPlane.z * normal.z) -
                ((origin.x * normal.x + origin.y * normal.y) + origin.z * normal.z);

            if (denominator == 0.0f) {
                if (0.0f > numerator) return false;
                continue;
            }

            const f32 t = numerator / denominator;
            if (0.0f > denominator) {
                if (t > enterFraction) {
                    enterFraction = t;
                    if (recordFaces) {
                        enterNormal = normal;
                        enterFace = i;
                    }
                }
            } else if (exitFraction > t) {
                exitFraction = t;
            }

            if (enterFraction > exitFraction) return false;
        }

        return true;
    }
};

}  // namespace

bool ShapeConvex::castRay(const QueryRecord& query, ShapeHits& hits) const {
    // 0x8F6AE0
    Clip clip;
    if (!clip.run(facePlanes, query.ray, true)) return false;

    hits.clear();

    if (clip.enterFraction > 0.0f) {
        const Vec3 origin = query.ray.origin;
        const Vec3 dir = query.ray.dir;
        ShapeHit hit;

        hit.distance = query.ray.length * clip.enterFraction;
        hit.normal = clip.enterNormal;
        hit.point = {dir.x * hit.distance + origin.x, origin.y + dir.y * hit.distance, origin.z + dir.z * hit.distance};
        hit.material = hitMaterial();
        hit.subIndex = clip.enterFace;
        hits.push_back(hit);
    }

    // (the exit, with the flags' 0x2: 0x8F6D4E)
    return !hits.empty();
}

bool ShapeConvex::anyRayHit(const QueryRecord& query) const {
    // 0x8F6960
    Clip clip;
    if (!clip.run(facePlanes, query.ray, false)) return false;

    return (query.flags & kQueryFlagExits) || clip.enterFraction > 0.0f;
}

// The triangle mesh's ray casts (vt+0xC 0x8F3B30 -> 0x8881A0 -> 0x888910, vt+0x10 0x8F3B10 ->
// 0x8883A0; docs/formats/motion_library.md 9.3): the tree's segment walk (0x886F60) gives the
// triangles the segment may cross, in its order, each one (filtered by its own material when the mesh has
// per-triangle materials) tested by Möller–Trumbore (0x888DB0, its barycentric slack 1e−5); the
// cast keeps every crossing whose triangle faces the ray (its normal, (P1 − P0) × (P2 − P1)
// normalised, at most 0 along the direction), one hit each, its sub-index the triangle's
// original index; the any-hit test stops at the first crossing facing it strictly (below 0). The
// record's flag 0x80 (+0x10) takes the back faces too (0x888CB7, 0x88883F): the sound
// propagation's ray sets it (docs/formats/sound.md, Field cutoff and propagation).
namespace {

struct Triangle {
    Vec3 corner0;  // scaled by the shape's scale
    Vec3 corner1;
    Vec3 corner2;
    Vec3 normal;  // unit
};

// 0x888910's (and 0x8883A0's) triangle: the points scaled lane by lane, the normal e1 × e2 with
// e1 = P1 − P0, e2 = P2 − P1, normalised by 1 / √((ny² + nx²) + nz²)
Triangle triangleOf(const MeshData& mesh, u32 triangleIndex, Vec3 scale) {
    const auto& indices = mesh.triangles()[triangleIndex];
    const Vec3 pointA = mesh.points()[indices[0]];
    const Vec3 pointB = mesh.points()[indices[1]];
    const Vec3 pointC = mesh.points()[indices[2]];
    Triangle triangle;

    triangle.corner0 = {pointA.x * scale.x, pointA.y * scale.y, pointA.z * scale.z};
    triangle.corner1 = {pointB.x * scale.x, pointB.y * scale.y, pointB.z * scale.z};
    triangle.corner2 = {pointC.x * scale.x, pointC.y * scale.y, pointC.z * scale.z};

    const f32 edge1X = triangle.corner1.x - triangle.corner0.x;
    const f32 edge1Y = triangle.corner1.y - triangle.corner0.y;
    const f32 edge1Z = triangle.corner1.z - triangle.corner0.z;
    const f32 edge2X = triangle.corner2.x - triangle.corner1.x;
    const f32 edge2Y = triangle.corner2.y - triangle.corner1.y;
    const f32 edge2Z = triangle.corner2.z - triangle.corner1.z;
    const f32 normalX = edge2Z * edge1Y - edge2Y * edge1Z;
    const f32 normalY = edge2X * edge1Z - edge2Z * edge1X;
    const f32 normalZ = edge2Y * edge1X - edge2X * edge1Y;
    const f32 inverseLength = 1.0f / std::sqrt((normalY * normalY + normalX * normalX) + normalZ * normalZ);

    triangle.normal = {normalX * inverseLength, normalY * inverseLength, normalZ * inverseLength};
    return triangle;
}

// 0x888DB0: the ray (origin, delta) against the triangle; the distance along the unit direction. The edges here
// both start at corner 0 (edge1 to corner 1, edge2 to corner 2), unlike triangleOf's.
bool rayTriangle(const Triangle& triangle, Vec3 origin, Vec3 delta, f32& t) {
    const f32 slack = kBarycentricSlack;  // the triangle's +0x54 (0x3727C5AC)
    const Vec3 corner0 = triangle.corner0;
    const Vec3 corner1 = triangle.corner1;
    const Vec3 corner2 = triangle.corner2;
    const f32 edge2Y = corner2.y - corner0.y;
    const f32 edge2Z = corner2.z - corner0.z;
    const f32 edge1X = corner1.x - corner0.x;
    const f32 edge1Y = corner1.y - corner0.y;
    const f32 edge2X = corner2.x - corner0.x;
    const f32 edge1Z = corner1.z - corner0.z;
    const f32 inverseDeltaLength = 1.0f / std::sqrt((delta.y * delta.y + delta.x * delta.x) + delta.z * delta.z);
    const f32 unitX = delta.x * inverseDeltaLength;
    const f32 unitY = delta.y * inverseDeltaLength;
    const f32 unitZ = delta.z * inverseDeltaLength;
    const f32 crossX = unitY * edge2Z - unitZ * edge2Y;
    const f32 crossY = unitZ * edge2X - unitX * edge2Z;
    const f32 crossZ = unitX * edge2Y - unitY * edge2X;
    const f32 determinant = (crossY * edge1Y + crossX * edge1X) + crossZ * edge1Z;

    if (determinant == 0.0f) return false;

    const f32 fromCornerX = origin.x - corner0.x;
    const f32 fromCornerZ = origin.z - corner0.z;
    const f32 inverseDeterminant = 1.0f / determinant;
    const f32 fromCornerY = origin.y - corner0.y;
    const f32 baryU = ((fromCornerY * crossY + fromCornerX * crossX) + fromCornerZ * crossZ) * inverseDeterminant;
    const f32 negatedSlack = -slack;

    if (negatedSlack > baryU) return false;

    const f32 upperLimit = slack + 1.0f;
    if (baryU > upperLimit) return false;

    const f32 sideX = fromCornerY * edge1Z - fromCornerZ * edge1Y;
    const f32 sideY = fromCornerZ * edge1X - fromCornerX * edge1Z;
    const f32 sideZ = fromCornerX * edge1Y - fromCornerY * edge1X;
    const f32 baryV = ((sideY * unitY + sideX * unitX) + sideZ * unitZ) * inverseDeterminant;

    if (negatedSlack > baryV) return false;
    if (baryV + baryU > upperLimit) return false;

    t = ((sideX * edge2X + sideY * edge2Y) + sideZ * edge2Z) * inverseDeterminant;
    const f32 deltaLengthSquared = (delta.x * delta.x + delta.y * delta.y) + delta.z * delta.z;

    return t >= 0.0f && deltaLengthSquared >= t * t;
}

// The triangles the segment may cross (the tree's walk 0x886F60, no extents; ContactMeshQueries.h), in the
// walk's order
template <class Fn>
void candidates(const ShapeMesh& mesh, const RayDescriptor& ray, Fn&& visit) {
    for (u16 triangleIndex : segmentCandidates(mesh, ray.origin, ray.dir, ray.length, Vec3{0, 0, 0}))
        if (!visit(u32(triangleIndex))) return;
}

// The per-triangle material filter (0x888A1C): the triangle's own material's queriesFlags
// against the record's materials' masks; the mesh's material when it has no per-triangle ones
// (the per-body filter tested that, 0x8D41F0)
const Material* filteredMaterial(const ShapeMesh& mesh, const QueryRecord& query, u32 triangleIndex, bool& passes) {
    passes = true;
    if (mesh.triangleMaterial.empty()) return mesh.hitMaterial();

    const Material* material = mesh.materialOf(triangleIndex);
    if (!material) material = &Material::defaultMaterial();

    passes = (query.materialAny & material->queriesFlags) != 0 &&
             (material->queriesFlags & query.materialAll) == query.materialAll;

    return material;
}

}  // namespace

bool ShapeMesh::castRay(const QueryRecord& query, ShapeHits& hits) const {
    // 0x888910
    const RayDescriptor& ray = query.ray;
    const Vec3 origin = ray.origin;
    const Vec3 delta{ray.dir.x * ray.length, ray.dir.y * ray.length, ray.dir.z * ray.length};

    hits.clear();

    candidates(*this, ray, [&](u32 triangleIndex) {
        bool passes = true;
        const Material* material = filteredMaterial(*this, query, triangleIndex, passes);
        if (!passes) return true;

        const Triangle triangle = triangleOf(*data, triangleIndex, scale);
        f32 t = 0.0f;
        if (!rayTriangle(triangle, origin, delta, t)) return true;

        const Vec3 normal = triangle.normal;
        const Vec3 dir = ray.dir;
        if ((dir.y * normal.y + dir.x * normal.x) + dir.z * normal.z > 0.0f && !(query.flags & kQueryFlagBackFaces))
            return true;  // a back face

        ShapeHit hit;
        hit.distance = t;
        hit.point = {origin.x + dir.x * t, origin.y + dir.y * t, dir.z * t + origin.z};
        hit.normal = normal;
        hit.material = material;
        hit.subIndex = data->originalIndex(triangleIndex);
        hits.push_back(hit);

        return true;
    });

    return !hits.empty();
}

bool ShapeMesh::anyRayHit(const QueryRecord& query) const {
    // 0x8883A0
    const RayDescriptor& ray = query.ray;
    const Vec3 origin = ray.origin;
    const Vec3 delta{ray.dir.x * ray.length, ray.dir.y * ray.length, ray.dir.z * ray.length};
    bool hit = false;

    candidates(*this, ray, [&](u32 triangleIndex) {
        bool passes = true;
        filteredMaterial(*this, query, triangleIndex, passes);
        if (!passes) return true;

        const Triangle triangle = triangleOf(*data, triangleIndex, scale);
        f32 t = 0.0f;
        if (!rayTriangle(triangle, origin, delta, t)) return true;

        const Vec3 normal = triangle.normal;
        const Vec3 dir = ray.dir;
        if ((normal.y * dir.y + normal.x * dir.x) + normal.z * dir.z >= 0.0f && !(query.flags & kQueryFlagBackFaces))
            return true;  // a back face (or edge-on)

        hit = true;

        return false;
    });

    return hit;
}

f32 bringRayNear(const RayDescriptor& ray, f32 extent, RayDescriptor& out) {
    // 0x8EF8B0 / 0x8EF1D0, in their order
    const Vec3 origin = ray.origin;
    const Vec3 dir = ray.dir;
    const f32 originLengthSquared = (origin.x * origin.x + origin.y * origin.y) + origin.z * origin.z;
    const f32 farDistance = extent * kNearFactor;

    if (!(originLengthSquared >= farDistance * farDistance)) {
        out = ray;
        return 0.0f;
    }

    // the distance along the direction to its closest point to the centre, and the stretch within `extent` of it
    const f32 closestApproach = -((dir.x * origin.x + dir.y * origin.y) + dir.z * origin.z);
    f32 start = closestApproach - extent;
    if (-start >= 0.0f) start = 0.0f;  // (COMISS −a, 0; JB keeps a)

    f32 end = closestApproach + extent;
    if (!(ray.length - end >= 0.0f)) end = ray.length;

    out.origin = {origin.x + dir.x * start, origin.y + dir.y * start, origin.z + dir.z * start};
    out.dir = dir;
    out.length = end - start;

    return start;
}

// The sphere's ray casts (vt+0xC 0x8EF5A0, vt+0x10 0x8EF470; docs/formats/motion_library.md 9.3):
// the ray brought near the centre first (0x8EF8B0), then the analytic crossing; the normal
// outward. A ray starting inside doesn't hit unless the flags have 0x2, which also gives the exit as a hit.
bool ShapeSphere::castRay(const QueryRecord& query, ShapeHits& hits) const {
    // 0x8EF5A0, in its order
    RayDescriptor nearRay;
    const f32 distanceOffset = bringRayNear(query.ray, radius * 2.0f, nearRay);
    const Vec3 origin = nearRay.origin;
    const Vec3 dir = nearRay.dir;
    const f32 originLengthSquared = (origin.y * origin.y + origin.x * origin.x) + origin.z * origin.z;
    const f32 radiusSquared = radius * radius;

    if (!(query.flags & kQueryFlagExits) && radiusSquared > originLengthSquared) return false;  // starting inside

    const f32 closing = (origin.x * dir.x + origin.y * dir.y) + origin.z * dir.z;
    if (originLengthSquared > radiusSquared && closing > 0.0f) return false;  // outside and moving away

    const f32 discriminant = (closing * closing - originLengthSquared) + radiusSquared;
    if (0.0f > discriminant) return false;

    const f32 root = std::sqrt(discriminant);
    const f32 t = -closing - root;
    if (t > nearRay.length) return false;

    hits.clear();

    if (t >= 0.0f) {
        const Vec3 point{origin.x + dir.x * t, origin.y + dir.y * t, origin.z + dir.z * t};
        ShapeHit hit;

        hit.distance = t + distanceOffset;
        const f32 inverseRadius = 1.0f / radius;
        hit.normal = {point.x * inverseRadius, point.y * inverseRadius, point.z * inverseRadius};
        hit.point = point;
        hit.material = hitMaterial();
        hit.subIndex = kNoSubIndex;
        hits.push_back(hit);
    }

    // 0x8EF7A8: with the flags' 0x2 (the hits from inside and the exits), the ray's exit at s − b, within the length, as
    // a hit of its own: the point on the sphere, the normal outward (not turned to the ray), its distance
    const f32 exitDistance = root - closing;
    if ((query.flags & kQueryFlagExits) && exitDistance <= nearRay.length) {
        const Vec3 point{origin.x + dir.x * exitDistance, origin.y + dir.y * exitDistance,
                         origin.z + dir.z * exitDistance};
        ShapeHit hit;

        hit.distance = exitDistance + distanceOffset;
        const f32 inverseRadius = 1.0f / radius;
        hit.normal = {point.x * inverseRadius, point.y * inverseRadius, point.z * inverseRadius};
        hit.point = point;
        hit.material = hitMaterial();
        hit.subIndex = kNoSubIndex;
        hits.push_back(hit);

        return true;
    }

    return !hits.empty();
}

bool ShapeSphere::anyRayHit(const QueryRecord& query) const {
    // 0x8EF470, in its order
    RayDescriptor nearRay;
    bringRayNear(query.ray, radius * 2.0f, nearRay);
    const Vec3 origin = nearRay.origin;
    const Vec3 dir = nearRay.dir;
    const f32 originLengthSquared = (origin.y * origin.y + origin.x * origin.x) + origin.z * origin.z;
    const f32 radiusSquared = radius * radius;

    if (!(query.flags & kQueryFlagExits) && radiusSquared > originLengthSquared) return false;

    const f32 closing = (origin.y * dir.y + origin.x * dir.x) + origin.z * dir.z;
    if (originLengthSquared > radiusSquared && closing > 0.0f) return false;

    const f32 closingSquared = closing * closing;
    const f32 discriminant = (closingSquared - originLengthSquared) + radiusSquared;
    if (0.0f > discriminant) return false;

    const f32 reach = nearRay.length + closing;
    const f32 reachSquared = reach * reach;
    if (closing > 0.0f) return reachSquared >= discriminant;
    if (0.0f > reach) return discriminant >= reachSquared && closingSquared >= discriminant;

    return closingSquared >= discriminant || reachSquared >= discriminant;
}

}  // namespace LyN::MotionLibrary
