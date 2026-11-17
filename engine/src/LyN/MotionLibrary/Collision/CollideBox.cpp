#include "MotionLibrary/Collision/CollideBox.h"

#include <bit>
#include <cmath>

#include "MotionLibrary/Collision/Polytope.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Collision/gjk_box_segment.h"
#include "MotionLibrary/Collision/PolytopeContacts.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"

// CollideBox (source): the contact routines of a box against a box, a capsule and a convex hull.
//   - collideBoxBox: the box pair (0x927D10): the faces' separating axes (faceAxes), the reference face's side planes
//     (referencePlanes), the other box's incident quad (incidentQuad), clipped and reduced to contacts.
//   - collideBoxCapsule: a box against a capsule's core segment (0x92A530): the GJK distance (apart: the closest
//     points, or the segment clipped by the nearest face) or the box as a polytope (touching).
//   - collideBoxHull: a box against a convex hull (0x92CD00), through the polytope routines (0x893B30).
// Was: collide_box_box.cpp (collideBoxBox), collide_box_capsule.cpp (collideBoxCapsule), collide_box_hull.cpp
// (collideBoxHull).
// Specified by docs/formats/motion_library.md 8.4 (known-bugs.md #100 for the capsule's parallel case).

namespace LyN::MotionLibrary {

namespace {

constexpr u32 kConvexKey = 0xFFFF0000u;  // the key a convex pair's contacts carry (+0x2C of the contact)

// The box pair's axis choice (0x929B00): an axis beats the best so far when
// best × 0.98 + the half extent × 0.01 < its separation (0xCB37E0, 0xCB37C0)
constexpr f32 kBoxFaceBiasScale = 0.98f;
constexpr f32 kBoxFaceBiasOffset = 0.01f;

// The box pair's planes and incident quad: the four side planes of the reference face, then its plane (0x9274E0)
constexpr u32 kBoxSidePlaneCount = 4;
constexpr u32 kBoxReferencePlaneCount = 5;
constexpr u32 kBoxReferencePlaneIndex = 4;  // the face's own plane, after the four side planes

// The feature id of an incident quad's point (0x926FE0): ((side code << 18 | corner code) << 12 | the reference face)
constexpr u32 kIncidentSideBase = 2;        // the side code when the reference box is the pair's A
constexpr u32 kIncidentSwappedSide = 4;     // added to the side code when the reference box is the pair's B
constexpr u32 kIncidentSideUnit = 0x40000;  // 1 << 18: the side code's place above the corner code
constexpr u32 kFeatureFaceShift = 12;       // the reference face's field width

// The box-capsule routine (0x92A530)
constexpr i32 kGjkStepLimit = 0x10;                                // the GJK distance's most steps (16)
constexpr f32 kApartDistance = std::bit_cast<f32>(0x34000000u);   // 0xCB37A0: FLT_EPSILON, the apart threshold
constexpr f32 kParallelCosine = std::bit_cast<f32>(0x3F7F3B64u);  // 0xCB37F0: 0.997, the face-parallel threshold
const V4 kOne = V4::splat(1.0f);                                  // 0xD25210

// 0x929B00's result: the reference face's outward normal and the separation along it, the face
// (+0x10: 0 +x, 1 −x, 2 +y, 3 −y, 4 +z, 5 −z of the reference box) and the axis (+0x11: 0–2 A's,
// 3–5 B's)
struct FaceAxis {
    V4 normal;
    f32 separation = 0;
    u8 face = 0, axis = 0;
};

// 0x929B00: false when separated
bool faceAxes(const Frame& frameA, V4 halfA, const Frame& frameB, V4 halfB, FaceAxis& out) {
    // B's axes in A's frame and A's in B's (0x8E1E30's inverses, 0x88C560), their magnitudes
    const M34 bInA = mulBA(inverse3(frameA.rotation()), frameB.rotation());
    const M34 aInB = mulBA(inverse3(frameB.rotation()), frameA.rotation());
    const V4 bInA0 = abs4(bInA.r0), bInA1 = abs4(bInA.r1), bInA2 = abs4(bInA.r2);
    const V4 aInB0 = abs4(aInB.r0), aInB1 = abs4(aInB.r1), aInB2 = abs4(aInB.r2);
    const V4 offset = frameB.t - frameA.t;
    const V4 offsetInA = rowDots(frameA.rotation(), offset);
    const V4 offsetInB = rowDots(frameB.rotation(), offset);

    // Each box's extent along the other's axes, then the separations
    const V4 extentB = halfB.zzzz() * bInA2 + (halfB.yyyy() * bInA1 + halfB.xxxx() * bInA0);
    const V4 extentA = halfA.zzzz() * aInB2 + (halfA.yyyy() * aInB1 + halfA.xxxx() * aInB0);
    const V4 separationA = (abs4(offsetInA) - halfA) - extentB;
    const V4 separationB = (abs4(offsetInB) - halfB) - extentA;
    const V4 largest = max4(separationA, separationB);

    if (!(largest.x <= 0.0f && largest.y <= 0.0f && largest.z <= 0.0f && largest.w <= 0.0f)) return false;

    // The best face, biased toward the first: best × 0.98 + h × 0.01 (0xCB37E0, 0xCB37C0) < s
    f32 best = separationA.x;
    u8 axis = 0;
    u8 face;
    V4 normal;

    if (0.0f < offsetInA.x) {
        face = 0;
        normal = frameA.r0;
    } else {
        normal = -frameA.r0;
        face = 1;
    }

    auto beats = [&](f32 separation, f32 halfExtent) {
        return best * kBoxFaceBiasScale + halfExtent * kBoxFaceBiasOffset < separation;
    };

    if (beats(separationA.y, halfA.y)) {
        best = separationA.y;
        axis = 1;

        if (0.0f < offsetInA.y) {
            normal = frameA.r1;
            face = 2;
        } else {
            normal = -frameA.r1;
            face = 3;
        }
    }

    if (beats(separationA.z, halfA.z)) {
        best = separationA.z;
        axis = 2;

        if (0.0f < offsetInA.z) {
            normal = frameA.r2;
            face = 4;
        } else {
            normal = -frameA.r2;
            face = 5;
        }
    }

    if (beats(separationB.x, halfB.x)) {
        best = separationB.x;
        axis = 3;

        if (0.0f < offsetInB.x) {
            normal = -frameB.r0;
            face = 1;
        } else {
            normal = frameB.r0;
            face = 0;
        }
    }

    if (beats(separationB.y, halfB.y)) {
        best = separationB.y;
        axis = 4;

        if (0.0f < offsetInB.y) {
            normal = -frameB.r1;
            face = 3;
        } else {
            normal = frameB.r1;
            face = 2;
        }
    }

    if (beats(separationB.z, halfB.z)) {
        best = separationB.z;
        axis = 5;

        if (0.0f < offsetInB.z) {
            normal = -frameB.r2;
            face = 5;
        } else {
            normal = frameB.r2;
            face = 4;
        }
    }

    out = {normal, best, face, axis};

    return true;
}

// 0x9274E0: the reference box's four side planes for its face (the slabs of its two other axes,
// (∓u, h_u ∓ t·u), (∓v, h_v ∓ t·v)) and the face's plane (n, n·t + h along it) as the fifth
void referencePlanes(ClipPlane planes[kBoxReferencePlaneCount], const FaceAxis& faceAxis, const Frame& frameA, V4 halfA,
                     const Frame& frameB, V4 halfB) {
    const bool referenceIsA = faceAxis.axis < 3;
    const Frame& frame = referenceIsA ? frameA : frameB;
    const V4 half = referenceIsA ? halfA : halfB;
    const u32 faceAxisIndex = faceAxis.axis % 3;
    const V4 rows[3] = {frame.r0, frame.r1, frame.r2};
    const f32 halfExtents[3] = {half.x, half.y, half.z};
    const u32 uIndex = faceAxisIndex == 0 ? 1 : 0;
    const u32 vIndex = faceAxisIndex == 2 ? 1 : 2;
    const V4 u = rows[uIndex];
    const V4 v = rows[vIndex];
    const f32 uOffset = dot3(frame.t, u);
    const f32 vOffset = dot3(frame.t, v);

    planes[0] = {(-u).xyz(), halfExtents[uIndex] - uOffset};
    planes[1] = {u.xyz(), halfExtents[uIndex] + uOffset};
    planes[2] = {(-v).xyz(), halfExtents[vIndex] - vOffset};
    planes[3] = {v.xyz(), halfExtents[vIndex] + vOffset};

    const V4 normal = faceAxis.normal.masked();

    planes[kBoxReferencePlaneIndex] = {normal.xyz(), dot3(frame.t, normal) + halfExtents[faceAxisIndex]};
}

// 0x926FE0: the incident box's face most opposed to the normal (its largest component of
// −(rows·n), the first of equals between x and y, then z), as four points in the world with their
// feature ids (((A's axis ? 2 : 6) << 18 | corner pair code) << 12 | the reference face)
u32 incidentQuad(ClipPoint* out, const FaceAxis& faceAxis, const Frame& frameA, V4 halfA, const Frame& frameB,
                 V4 halfB) {
    const bool referenceIsA = faceAxis.axis < 3;
    const Frame& frame = referenceIsA ? frameB : frameA;
    const V4 half = referenceIsA ? halfB : halfA;
    const V4 localNormal = -rowDots(frame.rotation(), faceAxis.normal.masked());
    const V4 absLocal = abs4(localNormal);
    u32 largestAxis;

    if (absLocal.x < absLocal.y)
        largestAxis = (absLocal.y < absLocal.z) ? 2 : 1;
    else
        largestAxis = (absLocal.x < absLocal.z) ? 2 : 0;

    // The corners (signs of 0xCB2800 .. 0xCB2860; (1, 1, 1) the half extents unscaled) and codes
    struct Corner {
        f32 signX, signY, signZ;
        u32 code;
    };

    // One quad per face (+x, −x, +y, −y, +z, −z): each corner's x y z signs and its corner pair code
    static constexpr Corner kQuads[6][4] = {
        {{1, 1, 1, 0x1000}, {1, -1, 1, 0x4000}, {1, -1, -1, 0x8000}, {1, 1, -1, 0x5000}},        // +x
        {{-1, 1, 1, 0x2001}, {-1, -1, 1, 0x3001}, {-1, -1, -1, 0x7001}, {-1, 1, -1, 0x6001}},    // −x
        {{1, 1, 1, 0x1002}, {1, 1, -1, 0x5002}, {-1, 1, -1, 0x6002}, {-1, 1, 1, 0x2002}},        // +y
        {{1, -1, 1, 0x4003}, {1, -1, -1, 0x8003}, {-1, -1, -1, 0x7003}, {-1, -1, 1, 0x3003}},    // −y
        {{1, 1, 1, 0x1004}, {-1, 1, 1, 0x2004}, {-1, -1, 1, 0x3004}, {1, -1, 1, 0x4004}},        // +z
        {{1, 1, -1, 0x5005}, {-1, 1, -1, 0x6005}, {-1, -1, -1, 0x7005}, {1, -1, -1, 0x8005}}};   // −z

    // A nested ternary: a helper or an if chain for it compiled to other instructions.
    const f32 component = largestAxis == 0 ? localNormal.x : (largestAxis == 1 ? localNormal.y : localNormal.z);
    const u32 quad = 2 * largestAxis + (0.0f < component ? 0 : 1);
    const u32 side = (u32(!referenceIsA) * kIncidentSwappedSide + kIncidentSideBase) * kIncidentSideUnit;

    for (u32 i = 0; i < 4; i++) {
        const Corner& corner = kQuads[quad][i];
        const V4 point = frame.apply({half.x * corner.signX, half.y * corner.signY, half.z * corner.signZ, 0});

        out[i] = {point.x, point.y, point.z, ((side | corner.code) << kFeatureFaceShift) | faceAxis.face};
    }

    return 4;
}

}  // namespace

u32 collideBoxBox(const CollisionPair& pair, Contact* out, u32 maxContacts) {
    const auto& boxA = static_cast<const ShapeBox&>(*pair.shapeA);
    const auto& boxB = static_cast<const ShapeBox&>(*pair.shapeB);
    const Frame frameA = masked(pair.frameA);
    const Frame frameB = masked(pair.frameB);
    const V4 halfA = V4::from(boxA.halfExtents);
    const V4 halfB = V4::from(boxB.halfExtents);
    FaceAxis faceAxis;

    if (!faceAxes(frameA, halfA, frameB, halfB, faceAxis)) return 0;

    ClipPlane planes[kBoxReferencePlaneCount];

    referencePlanes(planes, faceAxis, frameA, halfA, frameB, halfB);

    ClipPoint quadPoints[kClipMax];
    u32 pointCount = incidentQuad(quadPoints, faceAxis, frameA, halfA, frameB, halfB);

    pointCount = clipPolygon(quadPoints, pointCount, planes, kBoxSidePlaneCount);

    f32 separations[kClipMax];

    pointCount = filterClipped(separations, quadPoints, pointCount, planes[kBoxReferencePlaneIndex], pair.patchFilter);

    const V4 worldNormal = faceAxis.normal.masked();
    u32 count = 0;

    for (u32 i = 0; i < pointCount; i++) {
        if (maxContacts <= count) return count;

        const f32 separation = separations[i];

        if (!(separation < 0.0f)) continue;

        const ClipPoint& clipPoint = quadPoints[i];
        const V4 worldPoint{clipPoint.x, clipPoint.y, clipPoint.z, 0};
        const V4 movedBack = worldPoint - worldNormal * V4::splat(separation);
        Contact& contact = out[count++];

        if (faceAxis.axis <= 2) {
            contact.normal = worldNormal.xyz();
            contact.pointA = movedBack.xyz();
            contact.pointB = worldPoint.xyz();
        } else {
            contact.normal = (-worldNormal).xyz();
            contact.pointA = worldPoint.xyz();
            contact.pointB = movedBack.xyz();
        }

        contact.separation = separation;
        contact.featureId = clipPoint.w;
        contact.key = kConvexKey;
    }

    return count;
}

namespace {

// 0x92C690: the box's face along n: the axis whose component of n in the box's frame is the
// largest (|x| < |y| picks y unless |y| < |z|; else z when |x| < |z|), times two, plus one when
// that component is negative
u32 boxFaceAlong(const Frame& frame, V4 normal) {
    const V4 local = rowDots(frame.rotation(), normal);
    const f32 absX = std::fabs(local.x);
    const f32 absY = std::fabs(local.y);
    const f32 absZ = std::fabs(local.z);
    u32 axis;

    if (absX < absY)
        axis = absY < absZ ? 2 : 1;
    else
        axis = absX < absZ ? 2 : 0;

    // A nested ternary: a helper or an if chain for it compiled to other instructions.
    const f32 component = axis == 0 ? local.x : axis == 1 ? local.y : local.z;

    return axis * 2 + (component < 0.0f ? 1 : 0);
}

// 0x92B9E0: that face's plane in the world: the frame's row (negated for the negative side), the
// offset t·n + the half extent
V4 boxFacePlane(const Frame& frame, V4 halfExtents, u32 face) {
    const u32 axis = face / 2;

    // A nested ternary: a helper or an if chain for it compiled to other instructions.
    V4 normal = axis == 0 ? frame.r0 : axis == 1 ? frame.r1 : frame.r2;

    if (face & 1) normal = -normal;

    // A nested ternary: a helper or an if chain for it compiled to other instructions.
    const f32 halfExtent = axis == 0 ? halfExtents.x : axis == 1 ? halfExtents.y : halfExtents.z;

    return {normal.x, normal.y, normal.z, dot3(frame.t, normal) + halfExtent};
}

// 0x92B650: the face's four side planes: the other two axes' rows, each negated then not, offsets
// h − r·t and r·t + h
void boxFaceSidePlanes(V4 planes[4], const Frame& frame, V4 halfExtents, u32 face) {
    const u32 axis = face / 2;
    V4 rowA = frame.r0;
    V4 rowB = frame.r1;
    f32 halfA = halfExtents.x;
    f32 halfB = halfExtents.y;

    if (axis == 0) {
        rowA = frame.r1;
        halfA = halfExtents.y;
        rowB = frame.r2;
        halfB = halfExtents.z;
    } else if (axis == 1) {
        rowB = frame.r2;
        halfB = halfExtents.z;
    }

    const f32 offsetA = dot3(rowA, frame.t);
    const f32 offsetB = dot3(rowB, frame.t);

    planes[0] = {-rowA.x, -rowA.y, -rowA.z, halfA - offsetA};
    planes[1] = {rowA.x, rowA.y, rowA.z, offsetA + halfA};
    planes[2] = {-rowB.x, -rowB.y, -rowB.z, halfB - offsetB};
    planes[3] = {rowB.x, rowB.y, rowB.z, offsetB + halfB};
}

}  // namespace

u32 collideBoxCapsule(const CollisionPair& pair, Contact* out, u32 /*maxContacts*/) {
    const auto& box = static_cast<const ShapeBox&>(*pair.shapeA);
    const auto& capsule = static_cast<const ShapeCapsule&>(*pair.shapeB);
    const Frame boxFrame = masked(pair.frameA);
    const Frame capsuleFrame = masked(pair.frameB);  // 0x92CC50
    const V4 halfExtents = V4::from(box.halfExtents);
    const V4 radius = V4::splat(capsule.radius);

    // 0x92A530: the capsule's core segment in the world, the GJK distance to the box (0x8CEF10's
    // support object, at most 16 steps)
    const V4 segment[2] = {capsuleFrame.apply(V4{0.0f, -capsule.halfLength, 0.0f, 0.0f}),
                           capsuleFrame.apply(V4{0.0f, capsule.halfLength, 0.0f, 0.0f})};
    const GjkResult closest = gjkBoxSegment(boxFrame, halfExtents, segment, kGjkStepLimit);

    if (!(kApartDistance < closest.distance.x)) {
        // 0x92B24F: touching or crossing: the box as a polytope against the segment
        const BoxPolytope boxPolytope(box.halfExtents);
        const SegmentAxis axis = segmentAxis(boxFrame, boxPolytope.polytope, segment[0], segment[1]);

        if (axis.type == 0) {
            return segmentFaceContacts(out, boxFrame, boxPolytope.polytope, segment, radius, u32(axis.a), false);
        }

        if (axis.type == 2) {
            return segmentEdgeContact(out, boxFrame, boxPolytope.polytope, segment, radius, u32(axis.a), false);
        }

        return 0;
    }

    // 0x92A6A4: apart: the normal from the box's point to the segment's, the box's face along it
    const V4 difference = closest.onB - closest.onA;
    const V4 normal = (kOne / sqrt4(dot4(difference, difference))) * difference;
    const u32 face = boxFaceAlong(boxFrame, normal);
    const V4 plane = boxFacePlane(boxFrame, halfExtents, face);

    if (kParallelCosine < std::fabs(dot3(plane.masked(), normal))) {
        // 0x92A75E: the normal within 0.997 of the face's: the segment clipped by the face's four
        // side planes; two points left, a contact for each within the radius of the face's plane,
        // and none otherwise, without the closest points' (known-bugs.md #100)
        V4 sidePlanes[4];

        boxFaceSidePlanes(sidePlanes, boxFrame, halfExtents, face);

        // The two clip buffers take turns: four clips from `segmentPoints` to `scratchPoints` and back
        SegmentPoint segmentPoints[2] = {{segment[0].masked(), kSegmentFirstEndFeature | (face & kFeatureFaceMask)},
                                         {segment[1].masked(), kSegmentSecondEndFeature | (face & kFeatureFaceMask)}};
        SegmentPoint scratchPoints[2];
        u32 count = clipSegment(scratchPoints, segmentPoints, sidePlanes[0].masked(), sidePlanes[0].w);

        if (count == 2) count = clipSegment(segmentPoints, scratchPoints, sidePlanes[1].masked(), sidePlanes[1].w);
        if (count == 2) count = clipSegment(scratchPoints, segmentPoints, sidePlanes[2].masked(), sidePlanes[2].w);
        if (count == 2) count = clipSegment(segmentPoints, scratchPoints, sidePlanes[3].masked(), sidePlanes[3].w);

        if (count == 2) {  // 0x92B092
            const V4 faceNormal = plane.masked();
            u32 contactCount = 0;

            for (const SegmentPoint& point : segmentPoints) {
                const f32 distance = dot3(faceNormal, point.p) - plane.w;

                if (!(distance <= capsule.radius)) continue;

                Contact& contact = out[contactCount++];

                contact.normal = faceNormal.xyz();
                contact.separation = distance - capsule.radius;
                contact.pointA = (point.p - V4::splat(distance) * faceNormal).xyz();
                contact.featureId = point.feature;
                contact.pointB = (point.p - radius * faceNormal).xyz();
                contact.key = kConvexKey;
            }

            return contactCount;
        }
        // fewer than two points left: the closest points' contact (0x92AE77; with one left the exe
        // also takes its distance to the last plane, 0x92AE4F, and drops it)
    }

    // 0x92AE7E: one contact from the closest points, within the radius
    const f32 separation = closest.distance.x - capsule.radius;

    if (!(separation <= 0.0f)) return 0;

    Contact& contact = out[0];

    contact.normal = normal.xyz();
    contact.separation = separation;
    contact.pointA = closest.onA.xyz();
    contact.featureId = 0;
    contact.pointB = (closest.onB - radius * normal).xyz();
    contact.key = kConvexKey;

    return 1;
}

u32 collideBoxHull(const CollisionPair& pair, Contact* out, u32 maxContacts) {
    // 0x92CD00
    const auto& box = static_cast<const ShapeBox&>(*pair.shapeA);
    const auto& hull = static_cast<const ShapeConvex&>(*pair.shapeB);
    const BoxPolytope boxPolytope(box.halfExtents);
    const Frame frameA = masked(pair.frameA);
    const Frame frameB = masked(pair.frameB);
    const SatResult axis = querySat(frameA, boxPolytope.polytope, frameB, hull.polytope(), pair.edgeAxes);

    return polytopeContacts(out, maxContacts, frameA, boxPolytope.polytope, frameB, hull.polytope(), axis,
                            pair.patchFilter);
}

}  // namespace LyN::MotionLibrary
