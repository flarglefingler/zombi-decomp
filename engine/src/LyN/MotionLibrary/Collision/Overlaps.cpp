#include "MotionLibrary/Collision/Overlaps.h"

#include <cmath>
#include <algorithm>
#include <vector>

#include "MotionLibrary/Collision/Gjk.h"
#include "MotionLibrary/Shapes/ShapesShape.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/shape_sphere.h"
#include "MotionLibrary/Body.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/Collision/CollideTriangle.h"

// Overlaps (source): the yes/no overlap tests of the pair table (sphere, capsule, box, hull and triangle-mesh pairs),
// the overlap records' ring links, and the triangle mesh's routines against a box and a sphere with the separating-axis
// test of one triangle against a box.
//   - overlapShapes (a zone's test, the pair's vt+4) and overlapShapesQuery (a world query's, vt+8) pick the routine
//     for the two shapes' types: sphereSphere, sphereCapsule, capsuleCapsule, sphereBox, boxBox here, the portal
//     (mprOverlap, Gjk.h) for the rest with a hull, overlapMeshBox and overlapMeshSphere for a mesh.
//   - OverlapRecord::find / removeAt, linkOverlap / unlinkOverlap: the record's shape-pair list and its places in the
//     bodies' overlap rings.
//   - overlapTriangleBox: the separating-axis test of one triangle against a box (0x8CD280).
// Was: overlap_tests.cpp, overlap_record.cpp, overlap_mesh_box.cpp, overlap_mesh_sphere.cpp, overlap_triangle_box.cpp.
// Specified in docs/formats/motion_library.md 8.4, 8.5 and 9.3.

namespace LyN::MotionLibrary {

namespace {

// The shape types as the pair table keys them (the type's high bit, 0x8000, is a flag the table ignores: 0x88C150)
constexpr u32 kShapeTypeMask = 0x7FFF;
constexpr u32 kSphereType = Shape::kSphere & kShapeTypeMask;    // 2
constexpr u32 kBoxType = Shape::kBox & kShapeTypeMask;          // 3
constexpr u32 kCapsuleType = Shape::kCapsule & kShapeTypeMask;  // 4
constexpr u32 kHullType = Shape::kConvex & kShapeTypeMask;      // 5
constexpr u32 kMeshType = Shape::kTriMesh;                      // 6

// The ratio of the capsules' segments' squared lengths under which they count as parallel (the test at 0x92E0A0)
constexpr f32 kParallelSegmentsEpsilon = 1e-05f;

// Added to the magnitudes of the boxes' relative rotation, so that parallel edges don't make a zero axis (0xCB37B0,
// 0x92A050)
constexpr f32 kRotationEpsilon = 1e-5f;

// The box's three axes (and the three coordinates of a point)
constexpr int kAxisCount = 3;

// 0x925EF0 (the sphere pair's vt+4): the centres' squared distance, (y² + x²) + z², at most the
// radii's sum squared (B's radius first)
bool sphereSphere(const CollisionPair& pair) {
    const auto& sphereA = static_cast<const ShapeSphere&>(*pair.shapeA);
    const auto& sphereB = static_cast<const ShapeSphere&>(*pair.shapeB);
    const f32 radiiSum = sphereB.radius + sphereA.radius;
    const f32 offsetX = pair.frameA.t.x - pair.frameB.t.x;
    const f32 offsetY = pair.frameA.t.y - pair.frameB.t.y;
    const f32 offsetZ = pair.frameA.t.z - pair.frameB.t.z;

    return (offsetY * offsetY + offsetX * offsetX) + offsetZ * offsetZ <= radiiSum * radiiSum;
}

// 0x926970 (from 0x926B10, the sphere–capsule pair's vt+4, the frames' w lanes masked): the
// sphere's centre in the capsule's frame (each row's ((r.y·d.y + r.x·d.x) + r.z·d.z)), its height
// along the axis beyond the half length (MAXPS with 0), then (h² + x²) + z² against the radii's sum
// squared
bool sphereCapsule(const ShapeSphere& sphere, const Frame& sphereFrame, const ShapeCapsule& capsule,
                   const Frame& capsuleFrame) {
    const f32 offsetX = sphereFrame.t.x - capsuleFrame.t.x;
    const f32 offsetY = sphereFrame.t.y - capsuleFrame.t.y;
    const f32 offsetZ = sphereFrame.t.z - capsuleFrame.t.z;
    const f32 x = (capsuleFrame.r0.y * offsetY + capsuleFrame.r0.x * offsetX) + capsuleFrame.r0.z * offsetZ;
    const f32 y = (capsuleFrame.r1.y * offsetY + capsuleFrame.r1.x * offsetX) + capsuleFrame.r1.z * offsetZ;
    const f32 z = (capsuleFrame.r2.y * offsetY + capsuleFrame.r2.x * offsetX) + capsuleFrame.r2.z * offsetZ;
    const f32 heightBeyond = std::fabs(y) - capsule.halfLength;
    const f32 height = heightBeyond > 0.0f ? heightBeyond : 0.0f;  // MAXPS(heightBeyond, 0): 0 for a NaN
    const f32 radiiSum = sphere.radius + capsule.radius;

    return (height * height + x * x) + z * z <= radiiSum * radiiSum;
}

// 0x92E0A0 (from 0x92E470, the capsule pair's vt+4, the frames' w lanes masked): the closest points
// of the two core segments (each P − u to P + u, u = halfLength × the frame's Y row), clamped to
// them as Eberly's, and their squared distance, (y² + x²) + z², against the radii's sum squared
//
// Eberly's letters, for the segments P1 + s·d1 (A) and P2 + t·d2 (B), r = P1 − P2 (startOffset):
// a = d1·d1 (segmentLengthSquaredA), b = d1·d2 (segmentsDot), e = d2·d2 (segmentLengthSquaredB), c = d1·r
// (segmentADotStart), f = d2·r (segmentBDotStart); the s and t of the closest points are
// sNumerator / sDenominator and tNumerator / tDenominator.
//
// One routine of the exe, kept whole: its steps share the Eberly values, and a cut changes how the compiler
// lays them out.
bool capsuleCapsule(const ShapeCapsule& capsuleA, const Frame& frameA, const ShapeCapsule& capsuleB,
                    const Frame& frameB) {
    const f32 halfLengthA = capsuleA.halfLength;

    const f32 halfSegmentAX = halfLengthA * frameA.r1.x;
    const f32 halfSegmentAY = halfLengthA * frameA.r1.y;
    const f32 halfSegmentAZ = halfLengthA * frameA.r1.z;
    const f32 segmentAX = halfSegmentAX * 2.0f;
    const f32 segmentAY = halfSegmentAY * 2.0f;
    const f32 segmentAZ = halfSegmentAZ * 2.0f;
    const f32 halfLengthB = capsuleB.halfLength;
    const f32 halfSegmentBX = halfLengthB * frameB.r1.x;
    const f32 halfSegmentBY = halfLengthB * frameB.r1.y;
    const f32 halfSegmentBZ = halfLengthB * frameB.r1.z;
    const f32 segmentBX = halfSegmentBX * 2.0f;
    const f32 segmentBY = halfSegmentBY * 2.0f;
    const f32 segmentBZ = halfSegmentBZ * 2.0f;

    // r = (P1 − uA) − (P2 − uB)
    const f32 startOffsetX = (frameA.t.x - halfSegmentAX) - (frameB.t.x - halfSegmentBX);
    const f32 startOffsetY = (frameA.t.y - halfSegmentAY) - (frameB.t.y - halfSegmentBY);
    const f32 startOffsetZ = (frameA.t.z - halfSegmentAZ) - (frameB.t.z - halfSegmentBZ);
    const f32 segmentLengthSquaredA = (segmentAY * segmentAY + segmentAX * segmentAX) + segmentAZ * segmentAZ;
    const f32 segmentsDot = (segmentAY * segmentBY + segmentAX * segmentBX) + segmentAZ * segmentBZ;
    const f32 segmentLengthSquaredB = (segmentBY * segmentBY + segmentBX * segmentBX) + segmentBZ * segmentBZ;
    const f32 segmentADotStart = (segmentAY * startOffsetY + segmentAX * startOffsetX) + segmentAZ * startOffsetZ;
    const f32 segmentBDotStart = (startOffsetY * segmentBY + startOffsetX * segmentBX) + startOffsetZ * segmentBZ;
    f32 determinant = segmentLengthSquaredA * segmentLengthSquaredB - segmentsDot * segmentsDot;
    f32 sNumerator;
    f32 sDenominator;
    f32 tNumerator;
    f32 tDenominator;

    if (std::fabs(determinant) <= segmentLengthSquaredA * kParallelSegmentsEpsilon) {
        // Parallel: s 0, t from f / e
        sNumerator = 0.0f;
        sDenominator = segmentLengthSquaredB;
        tNumerator = segmentBDotStart;
        tDenominator = segmentLengthSquaredB;
    } else {
        sNumerator = segmentBDotStart * segmentsDot - segmentADotStart * segmentLengthSquaredB;
        tNumerator = segmentLengthSquaredA * segmentBDotStart - segmentADotStart * segmentsDot;
        sDenominator = determinant;
        tDenominator = determinant;

        if (sNumerator < 0.0f) {
            sNumerator = 0.0f;
            tNumerator = segmentBDotStart;
            tDenominator = segmentLengthSquaredB;
        } else if (determinant < sNumerator) {
            sNumerator = determinant;
            tNumerator = segmentBDotStart + segmentsDot;
            tDenominator = segmentLengthSquaredB;
        }
    }

    f32 closestS = 0.0f;
    f32 closestT = 0.0f;

    if (tNumerator < 0.0f) {
        closestT = 0.0f;
        const f32 numerator = -segmentADotStart;

        if (!(numerator < 0.0f)) {
            closestS = segmentLengthSquaredA < numerator ? 1.0f : numerator / segmentLengthSquaredA;
        }
    } else if (tDenominator < tNumerator) {
        closestT = 1.0f;
        const f32 numerator = -segmentADotStart + segmentsDot;

        if (!(numerator < 0.0f)) {
            closestS = segmentLengthSquaredA < numerator ? 1.0f : numerator / segmentLengthSquaredA;
        }
    } else {
        closestS = sNumerator / sDenominator;
        closestT = tNumerator / tDenominator;
    }

    const f32 pointX = (closestS * segmentAX + startOffsetX) - closestT * segmentBX;
    const f32 pointY = (closestS * segmentAY + startOffsetY) - closestT * segmentBY;
    const f32 pointZ = (closestS * segmentAZ + startOffsetZ) - closestT * segmentBZ;
    const f32 radiiSum = capsuleA.radius + capsuleB.radius;

    return (pointY * pointY + pointX * pointX) + pointZ * pointZ <= radiiSum * radiiSum;
}

// 0x926450 (from 0x9265D0, the sphere–box pair's vt+4, the frames' w lanes masked): the sphere's
// centre in the box's frame (each row's (r.y·d.y + r.x·d.x) + r.z·d.z), each component's distance
// beyond the half extent (MAXPS with 0), its length squared (y² + x²) + z² against the radius squared
bool sphereBox(const ShapeSphere& sphere, const Frame& sphereFrame, const ShapeBox& box, const Frame& boxFrame) {
    const Frame maskedBoxFrame = masked(boxFrame);
    const V4 local = rowDots(maskedBoxFrame.rotation(), masked(sphereFrame).t - maskedBoxFrame.t);
    const V4 beyond = max4(abs4(local) - V4::from(box.halfExtents), V4{});

    return dot3(beyond, beyond) <= sphere.radius * sphere.radius;
}

// 0x92A050 (the box pair's vt+4, the frames' w lanes masked): the separating axes of two boxes
// (Gottschalk's fifteen) with 1e−5 added to the rotation's magnitudes (0xCB37B0, w 0): B in A's
// frame, R = A's rows · B's (each (y + x) + z), t = (B.t − A.t) in A's frame (rowDots); A's three
// axes, B's three, then A's axes × B's three at a time
bool boxBox(const ShapeBox& boxA, const Frame& unmaskedFrameA, const ShapeBox& boxB, const Frame& unmaskedFrameB) {
    const Frame frameA = masked(unmaskedFrameA);
    const Frame frameB = masked(unmaskedFrameB);
    const V4 halfA = V4::from(boxA.halfExtents);
    const V4 halfB = V4::from(boxB.halfExtents);

    // One row of R: B's three rows against A's axis
    auto row = [&](V4 axis) { return V4{dot3(frameB.r0, axis), dot3(frameB.r1, axis), dot3(frameB.r2, axis), 0}; };

    const V4 rotation0 = row(frameA.r0);
    const V4 rotation1 = row(frameA.r1);
    const V4 rotation2 = row(frameA.r2);
    const V4 offset = rowDots(frameA.rotation(), frameB.t - frameA.t);
    const V4 epsilon{kRotationEpsilon, kRotationEpsilon, kRotationEpsilon, 0};
    const V4 absRotation0 = abs4(rotation0) + epsilon;
    const V4 absRotation1 = abs4(rotation1) + epsilon;
    const V4 absRotation2 = abs4(rotation2) + epsilon;

    // Whether every lane of |value| is within the radius's (the box's projections' reach)
    auto within = [](V4 value, V4 reach) {
        const V4 magnitude = abs4(value);
        return magnitude.x <= reach.x && magnitude.y <= reach.y && magnitude.z <= reach.z && magnitude.w <= reach.w;
    };

    // A's axes
    if (!within(offset, rowDots({absRotation0, absRotation1, absRotation2}, halfB) + halfA)) return false;

    // B's axes
    const V4 offsetOnB = offset.zzzz() * rotation2 + (offset.yyyy() * rotation1 + offset.xxxx() * rotation0);
    if (!within(offsetOnB,
                (halfA.zzzz() * absRotation2 + (halfA.yyyy() * absRotation1 + halfA.xxxx() * absRotation0)) + halfB))
        return false;

    // A's axes × B's (|R|'s rows against B's half extents turned: 0x9122C0's sum for the last)
    auto across = [&](V4 absRow) { return absRow.yzx() * halfB.zxy() + absRow.zxy() * halfB.yzx(); };
    if (!within(offset.zzzz() * rotation1 - offset.yyyy() * rotation2,
                (halfA.yyyy() * absRotation2 + halfA.zzzz() * absRotation1) + across(absRotation0)))
        return false;
    if (!within(offset.xxxx() * rotation2 - offset.zzzz() * rotation0,
                (halfA.xxxx() * absRotation2 + halfA.zzzz() * absRotation0) + across(absRotation1)))
        return false;

    return within(offset.yyyy() * rotation0 - offset.xxxx() * rotation1,
                  (halfA.xxxx() * absRotation1 + halfA.yyyy() * absRotation0) + across(absRotation2));
}

}  // namespace

bool overlapShapes(const CollisionPair& pair) {
    // 0x88C150's table entry, then its vt+4
    const u32 typeA = pair.shapeA->type() & kShapeTypeMask;
    const u32 typeB = pair.shapeB->type() & kShapeTypeMask;

    if (typeA == kSphereType && typeB == kSphereType) return sphereSphere(pair);

    if (typeA == kSphereType && typeB == kCapsuleType)
        return sphereCapsule(static_cast<const ShapeSphere&>(*pair.shapeA), pair.frameA,
                             static_cast<const ShapeCapsule&>(*pair.shapeB), pair.frameB);

    if (typeA == kCapsuleType && typeB == kSphereType)  // 0x907C00: the pair swapped into 0x926B10
        return sphereCapsule(static_cast<const ShapeSphere&>(*pair.shapeB), pair.frameB,
                             static_cast<const ShapeCapsule&>(*pair.shapeA), pair.frameA);

    if (typeA == kCapsuleType && typeB == kCapsuleType)
        return capsuleCapsule(static_cast<const ShapeCapsule&>(*pair.shapeA), pair.frameA,
                              static_cast<const ShapeCapsule&>(*pair.shapeB), pair.frameB);

    if (typeA == kSphereType && typeB == kBoxType)  // 0x9265D0
        return sphereBox(static_cast<const ShapeSphere&>(*pair.shapeA), pair.frameA,
                         static_cast<const ShapeBox&>(*pair.shapeB), pair.frameB);

    if (typeA == kBoxType && typeB == kSphereType)  // 0x907AA0: the pair swapped into 0x9265D0
        return sphereBox(static_cast<const ShapeSphere&>(*pair.shapeB), pair.frameB,
                         static_cast<const ShapeBox&>(*pair.shapeA), pair.frameA);

    if (typeA == kBoxType && typeB == kBoxType)  // 0x92A050
        return boxBox(static_cast<const ShapeBox&>(*pair.shapeA), pair.frameA,
                      static_cast<const ShapeBox&>(*pair.shapeB), pair.frameB);

    // MPR (0x91ACF0): the box–capsule pair and every pair with a hull, written for the lower type
    // first; the other order swaps the pair into it (0x906B80 for capsule–box, the hull rows'
    // likewise)
    const bool hull = (typeA == kHullType || typeB == kHullType) && typeA >= kSphereType && typeA <= kHullType &&
                      typeB >= kSphereType && typeB <= kHullType;
    if ((typeA == kBoxType && typeB == kCapsuleType) || (hull && typeA <= typeB)) return mprOverlap(pair);
    if ((typeA == kCapsuleType && typeB == kBoxType) || (hull && typeB < typeA)) return mprOverlap(pair.swapped());

    // The meshes' pairs (the zones' overlaps, vt+4): a sphere or a box with a mesh, whose triangles
    // are filtered by the materials' groups and rules (0x91C940, 0x91E730; the other order's
    // wrappers 0x907940 and 0x907520 swap the pair into them)
    if (typeA == kMeshType && typeB == kBoxType) return overlapMeshBox(pair, MeshOverlapFilter::pair());
    if (typeA == kBoxType && typeB == kMeshType) return overlapMeshBox(pair.swapped(), MeshOverlapFilter::pair());
    if (typeA == kMeshType && typeB == kSphereType) return overlapMeshSphere(pair, MeshOverlapFilter::pair());
    if (typeA == kSphereType && typeB == kMeshType) return overlapMeshSphere(pair.swapped(), MeshOverlapFilter::pair());

    // [I] the capsule's and the hull's mesh pairs (0x920EA0, 0x925560's neighbours) and type 7's aren't
    // transcribed (the note on overlapShapes in Overlaps.h)
    return false;
}

bool overlapShapesQuery(const CollisionPair& pair, u32 materialAny, u32 materialAll) {
    // 0x88C150's table entry, then its vt+8
    const u32 typeA = pair.shapeA->type() & kShapeTypeMask;
    const u32 typeB = pair.shapeB->type() & kShapeTypeMask;
    const MeshOverlapFilter filter = MeshOverlapFilter::query(materialAny, materialAll);

    if (typeA == kMeshType && typeB == kBoxType) return overlapMeshBox(pair, filter);                  // 0x91EE90
    if (typeA == kBoxType && typeB == kMeshType) return overlapMeshBox(pair.swapped(), filter);        // 0x908860
    if (typeA == kMeshType && typeB == kSphereType) return overlapMeshSphere(pair, filter);            // 0x91CF20
    if (typeA == kSphereType && typeB == kMeshType) return overlapMeshSphere(pair.swapped(), filter);  // 0x908DC9's

    return overlapShapes(pair);
}

namespace {

// The record joins an empty ring as its head, else right after the head
void link(std::vector<OverlapRecord*>& ring, OverlapRecord* record) {
    if (ring.empty())
        ring.push_back(record);
    else
        ring.insert(ring.begin() + 1, record);
}

void unlink(std::vector<OverlapRecord*>& ring, OverlapRecord* record) {
    auto found = std::find(ring.begin(), ring.end(), record);
    if (found == ring.end()) return;

    if (found == ring.begin() && ring.size() > 1) {
        // The head was the record: the new head is its previous, the ring's last
        ring.front() = ring.back();
        ring.pop_back();
        return;
    }

    ring.erase(found);
}

}  // namespace

i32 OverlapRecord::find(u16 entryA, u16 entryB) const {
    for (size_t i = 0; i < pairs.size(); i++) {
        if (u16(pairs[i]) == entryA && u16(pairs[i] >> 16) == entryB) return i32(i);
    }

    return -1;
}

void OverlapRecord::removeAt(u32 i) {
    pairs[i] = pairs.back();
    pairs.pop_back();
}

void linkOverlap(OverlapRecord& record) {
    link(record.bodyA->overlaps, &record);
    link(record.bodyB->overlaps, &record);
}

void unlinkOverlap(OverlapRecord& record) {
    unlink(record.bodyA->overlaps, &record);
    unlink(record.bodyB->overlaps, &record);
}

// 0x91EE90 and 0x91E730 (the pair's vt+8 and vt+4, one routine here): kept whole, as the exe's one routine, so that
// the compiler lays out its steps as before (the mesh query, the per-triangle filter, the triangle's points).
bool overlapMeshBox(const CollisionPair& pair, const MeshOverlapFilter& filter) {
    const auto& mesh = static_cast<const ShapeMesh&>(*pair.shapeA);
    const auto& box = static_cast<const ShapeBox&>(*pair.shapeB);
    const MeshData& data = *mesh.data;

    // The pair's frames with their w lanes cleared (ANDPS 0xDB5B20, 0x91EEB6 to 0x91EF3E)
    const Frame frameA = masked(pair.frameA);
    const Frame frameB = masked(pair.frameB);

    // 0x91EF53 to 0x91F055: the box in the mesh's frame, its box (the shape's vt+8) divided by the
    // mesh's scale (1 / scale, DIVSS 0xD250C0)
    const Frame local = compose(frameB, inverse(frameA));
    const Aabb bounds = box.aabb(local.toTransform());
    const Vec3 inverseScale{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{bounds.min.x * inverseScale.x, bounds.min.y * inverseScale.y, bounds.min.z * inverseScale.z},
                     {bounds.max.x * inverseScale.x, bounds.max.y * inverseScale.y, bounds.max.z * inverseScale.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);  // 0x886F40

    // The box's half extents (+0x18) with the w lane cleared
    const V4 half = V4::from(box.halfExtents).masked();
    const bool perTriangleMaterials = !mesh.triangleMaterial.empty();  // +0x28 (0x91F224)

    for (u16 triangle : triangles) {
        if (perTriangleMaterials) {
            // The triangle's material (the table's byte at its index, else the shape's own) against
            // the filter: vt+8's query masks (0x91F234 to 0x91F25F, 0x91D2A4 to 0x91D2DB) or vt+4's
            // groups and rules (MeshOverlapFilter in Overlaps.h)
            const Material* material = mesh.materialOf(triangle);
            if (!filter.admits(material ? *material : Material::defaultMaterial(), *pair.shapeB)) continue;
        }

        // 0x91F268 to 0x91F51D: the triangle's three points (the index array +0x24 at 3t + k, no
        // 16-bit wrap), each scaled, through the mesh's frame, less the box's centre, then onto the
        // box's axes (the rows' dots summed (y + x) + z)
        auto point = [&](u32 k) {
            const Vec3 vertex = data.points()[data.index(u32(triangle) * 3u + k)];
            const V4 scaled = V4{mesh.scale.x * vertex.x, mesh.scale.y * vertex.y, mesh.scale.z * vertex.z, 0};
            const V4 relative = frameA.apply(scaled) - frameB.t;

            return rowDots(frameB.rotation(), relative).xyz();
        };

        if (overlapTriangleBox(point(0), point(1), point(2), half.xyz())) return true;  // 0x8CD280
    }

    return false;
}

// 0x91CF20 and 0x91C940 (the pair's vt+8 and vt+4, one routine here): kept whole for the same reason as
// overlapMeshBox.
bool overlapMeshSphere(const CollisionPair& pair, const MeshOverlapFilter& filter) {
    const auto& mesh = static_cast<const ShapeMesh&>(*pair.shapeA);
    const auto& sphere = static_cast<const ShapeSphere&>(*pair.shapeB);
    const MeshData& data = *mesh.data;

    // The pair's frames with their w lanes cleared (ANDPS 0xDB5B20, 0x91CF46 to 0x91CFC5)
    const Frame frameA = masked(pair.frameA);
    const Frame frameB = masked(pair.frameB);

    // 0x91CFFC to 0x91D0F7: the sphere in the mesh's frame (0x8E1E30 for the inverse, 0x88C560 for
    // the rotation, the centre ((r0·x + t) + r1·y) + r2·z), its box (the shape's vt+8) divided by
    // the mesh's scale (1 / scale, DIVSS 0xD250C0)
    const Frame local = compose(frameB, inverse(frameA));
    const V4 centre = local.t;
    const Aabb bounds = sphere.aabb(local.toTransform());
    const Vec3 inverseScale{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{bounds.min.x * inverseScale.x, bounds.min.y * inverseScale.y, bounds.min.z * inverseScale.z},
                     {bounds.max.x * inverseScale.x, bounds.max.y * inverseScale.y, bounds.max.z * inverseScale.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);  // 0x886F40

    // The radius squared (MULPS 0x91CFE2)
    const f32 radiusSquared = sphere.radius * sphere.radius;
    const bool perTriangleMaterials = !mesh.triangleMaterial.empty();  // +0x28 (0x91D2A0)

    for (u16 triangle : triangles) {
        if (perTriangleMaterials) {
            // The triangle's material (the table's byte at its index, else the shape's own) against
            // the filter: vt+8's query masks (0x91F234 to 0x91F25F, 0x91D2A4 to 0x91D2DB) or vt+4's
            // groups and rules (MeshOverlapFilter in Overlaps.h)
            const Material* material = mesh.materialOf(triangle);
            if (!filter.admits(material ? *material : Material::defaultMaterial(), *pair.shapeB)) continue;
        }

        // 0x91D2DF to 0x91D3E5: the triangle's three points (the index array +0x24 at 3t + k), each
        // scaled, the w lane cleared; they stay in the mesh's frame
        auto point = [&](u32 k) {
            const Vec3 vertex = data.points()[data.index(u32(triangle) * 3u + k)];
            return V4{mesh.scale.x * vertex.x, mesh.scale.y * vertex.y, mesh.scale.z * vertex.z, 0};
        };

        const V4 nearest = closestPointOnTriangle(centre, point(0), point(1), point(2));  // 0x8CB7D0

        // 0x91D411 to 0x91D448: the centre less the point, squared and summed (y² + x²) + z², against
        // the radius squared (CMPLEPS)
        const V4 offset = centre - nearest;
        if (dot3(offset, offset) <= radiusSquared) return true;
    }

    return false;
}

namespace {

// MAXPS / MINPS: the second operand when the comparison fails or either is a NaN
inline f32 maxps(f32 first, f32 second) { return first > second ? first : second; }
inline f32 minps(f32 first, f32 second) { return first < second ? first : second; }

// 0x8D0B10 (and the inline copies): left × right, each component's minuend from the second vector's
// lane: (right.z·left.y − right.y·left.z, right.x·left.z − right.z·left.x, right.y·left.x − right.x·left.y)
inline Vec3 crossBA(Vec3 left, Vec3 right) {
    return {right.z * left.y - right.y * left.z, right.x * left.z - right.z * left.x,
            right.y * left.x - right.x * left.y};
}

// 0x879770 (and the inline copies): the dot product, summed (y + x) + z
inline f32 project(Vec3 point, Vec3 axis) { return (point.y * axis.y + point.x * axis.x) + point.z * axis.z; }

// The reach of the box along `axis`: (hx·|x| + hy·|y|) + hz·|z|
inline f32 reach(Vec3 half, Vec3 axis) {
    return (half.x * std::fabs(axis.x) + half.y * std::fabs(axis.y)) + half.z * std::fabs(axis.z);
}

// The axis separates when the box's reach is below the larger of the triangle's lowest projection
// and its highest negated (MAXPS(−max, min)): the triangle lies beyond the reach on one side
inline bool separates(f32 reachAlong, f32 lowest, f32 highest) { return reachAlong < maxps(-highest, lowest); }

// An axis from an edge with three projections (the second to ninth tests)
inline bool separatesThree(Vec3 point0, Vec3 point1, Vec3 point2, Vec3 axis, f32 boxReach) {
    const f32 projection0 = project(point0, axis);
    const f32 projection1 = project(point1, axis);
    const f32 projection2 = project(point2, axis);
    const f32 lowest = minps(projection0, minps(projection1, projection2));
    const f32 highest = maxps(maxps(projection0, projection1), projection2);

    return separates(boxReach, lowest, highest);
}

}  // namespace

// 0x8CD280, kept whole: the nine edge axes, the box's three and the plane, in the exe's order
bool overlapTriangleBox(Vec3 point0, Vec3 point1, Vec3 point2, Vec3 half) {
    // The edges (p1 − p0, p2 − p1, p0 − p2) and the unit axes the library keeps (X at 0xD25130)
    const Vec3 edge0 = {point1.x - point0.x, point1.y - point0.y, point1.z - point0.z};
    const Vec3 edge1 = {point2.x - point1.x, point2.y - point1.y, point2.z - point1.z};
    const Vec3 edge2 = {point0.x - point2.x, point0.y - point2.y, point0.z - point2.z};
    const Vec3 unitX = {1.0f, 0.0f, 0.0f};
    const Vec3 unitY = {0.0f, 1.0f, 0.0f};
    const Vec3 unitZ = {0.0f, 0.0f, 1.0f};

    // The X axis crossed with each edge, written out (e × X): the box's reach has no X term
    auto edgeAcrossX = [&](Vec3 edge) {
        return Vec3{edge.z * unitX.y - edge.y * unitX.z, edge.x * unitX.z - edge.z * unitX.x,
                    edge.y * unitX.x - edge.x * unitX.y};
    };

    auto reachYZ = [&](Vec3 axis) { return half.y * std::fabs(axis.y) + half.z * std::fabs(axis.z); };

    // 1: e0 × X, with the first and last point (the first edge is perpendicular to the axis)
    {
        const Vec3 axis = edgeAcrossX(edge0);
        const f32 projection0 = project(point0, axis);
        const f32 projection2 = project(point2, axis);

        if (separates(reachYZ(axis), minps(projection0, projection2), maxps(projection0, projection2))) return false;
    }

    // 2, 3: e1 × X, e2 × X
    for (const Vec3& edge : {edge1, edge2}) {
        const Vec3 axis = edgeAcrossX(edge);

        if (separatesThree(point0, point1, point2, axis, reachYZ(axis))) return false;
    }

    // 4: e0 × Y, written out
    {
        const Vec3 axis = {edge0.z * 1.0f - edge0.y * 0.0f, edge0.x * 0.0f - edge0.z * 0.0f,
                           edge0.y * 0.0f - edge0.x * 1.0f};

        if (separatesThree(point0, point1, point2, axis, reach(half, axis))) return false;
    }

    // 5, 6: Y × e1, Y × e2 (0x8D0B10)
    for (const Vec3& edge : {edge1, edge2}) {
        const Vec3 axis = crossBA(unitY, edge);

        if (separatesThree(point0, point1, point2, axis, reach(half, axis))) return false;
    }

    // 7, 8, 9: Z × e0, Z × e1, Z × e2
    for (const Vec3& edge : {edge0, edge1, edge2}) {
        const Vec3 axis = crossBA(unitZ, edge);

        if (separatesThree(point0, point1, point2, axis, reach(half, axis))) return false;
    }

    // The box's axes: the triangle's highest coordinate below −h, its lowest above h. The maximum
    // is taken over the second and third point first, then the first
    const f32 coordinates0[kAxisCount] = {point0.x, point0.y, point0.z};
    const f32 coordinates1[kAxisCount] = {point1.x, point1.y, point1.z};
    const f32 coordinates2[kAxisCount] = {point2.x, point2.y, point2.z};
    const f32 halfExtents[kAxisCount] = {half.x, half.y, half.z};

    for (int k = 0; k < kAxisCount; k++) {
        const f32 highest = maxps(coordinates0[k], maxps(coordinates1[k], coordinates2[k]));
        if (highest < -halfExtents[k]) return false;

        const f32 lowest = minps(coordinates0[k], minps(coordinates1[k], coordinates2[k]));
        if (halfExtents[k] < lowest) return false;
    }

    // The triangle's plane: n = e0 × e1, |n·p0| within the box's reach along n
    const Vec3 normal = crossBA(edge0, edge1);

    return std::fabs(project(point0, normal)) <= reach(half, normal);
}

}  // namespace LyN::MotionLibrary
