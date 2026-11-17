#include "MotionLibrary/Collision/PolytopeContacts.h"

#include <cmath>
#include <bit>

#include "MotionLibrary/Collision/Polytope.h"

// PolytopeContacts (source): the contacts of convex polytopes from their separating axis.
//   - polytopeContacts: two polytopes' contacts, a reference face's clipped incident face (faceContacts) or an edge
//     pair's closest points (edgeContact); polytopeSidePlanes builds the reference face's side planes.
//   - clipSegment / clipSegmentByPlanes: a capsule's core segment clipped by planes.
//   - segmentAxis, segmentFaceContacts, segmentEdgeContact: a polytope against a capsule's core segment (the
//     separating axis from the faces then the edges, and the contacts of the one that wins).
// Was: polytope_contacts.cpp (the two-polytope contacts), polytope_segment.cpp (the segment routines).
// Specified by docs/formats/motion_library.md 8.4.

namespace LyN::MotionLibrary {

namespace {

constexpr u32 kConvexKey = 0xFFFF0000u;  // the key a convex pair's contacts carry (+0x2C of the contact)

// The feature id of a clipped incident point (0x893A20): its index in the face (6 bits), a side code (2, plus 4 when
// the reference polytope is the pair's B) above it, the incident face and the reference face (12 bits each)
constexpr u32 kFeaturePointMask = 0x3F;  // the point's index in the incident face
constexpr u32 kFeatureSideShift = 6;     // where the side code sits above the point's index
constexpr u32 kFeatureSideBase = 2u;     // the side code when the reference polytope is the pair's A
constexpr u32 kFeatureSwappedSide = 4u;  // added to the side code when the reference polytope is the pair's B
constexpr u32 kFeatureFaceShift = 12;    // the width of one face field of the feature id

// The parallel test of the closest points of two edges (0x893BC0, 0x92BB30), clamped as Eberly's
constexpr f32 kEdgeParallelEpsilon = std::bit_cast<f32>(0x3727C5ACu);  // 0xCB28A0: 1e-5, the test's factor

// The segment axis (0x92C5D0, 0x92C770, 0x92CAB0)
constexpr f32 kLowestSeparation = -3.4028235e38f;                     // 0xCB28F0: no axis found yet
constexpr f32 kEdgeCrossingLimit = -std::bit_cast<f32>(0x358637BDu);  // 0xD251B0: −1e−6
constexpr f32 kFaceBiasScale = std::bit_cast<f32>(0x3F7AE148u);       // 0.98: the face's separation is scaled by it
constexpr f32 kFaceBiasOffset = std::bit_cast<f32>(0x3C23D70Au);      // 0.01: and this is added to it
const V4 kOne = V4::splat(1.0f);                                      // 0xD25210

// A point through a frame: ((r0·p.x + T) + r1·p.y) + r2·p.z per component (Frame::apply)
Vec3 transformPoint(const Frame& frame, Vec3 point) { return frame.apply(V4::from(point)).xyz(); }

// A direction through a frame's rotation: (r0·v.x + r1·v.y) + r2·v.z per component (mulRows)
Vec3 rotateDirection(const Frame& frame, Vec3 direction) {
    return mulRows(frame.rotation(), V4::from(direction)).xyz();
}

// The closest point's parameter on an edge when the other edge's parameter is clamped to its end: reach / length²
// limited to the edge (0 to 1)
f32 clampToEdge(f32 reach, f32 lengthSquared) {
    if (reach < 0.0f) return 0.0f;
    if (lengthSquared < reach) return 1.0f;

    return reach / lengthSquared;
}

}  // namespace

u32 polytopeSidePlanes(ClipPlane* planes, const Frame& frameA, const Polytope& polytopeA, u32 faceIndex) {
    // 0x8934F0: each edge × the face's normal, normalised, into the world
    const PolytopeFace& face = polytopeA.faces[faceIndex];
    const Vec3 faceNormal = face.normal;
    u32 count = 0;
    Vec3 previousPoint = polytopeA.points[polytopeA.indices[face.first + face.count - 1]];

    for (u32 k = 0; k < face.count; k++) {
        const Vec3 currentPoint = polytopeA.points[polytopeA.indices[face.first + k]];
        const Vec3 edge{currentPoint.x - previousPoint.x, currentPoint.y - previousPoint.y,
                        currentPoint.z - previousPoint.z};
        Vec3 sideDirection{edge.y * faceNormal.z - edge.z * faceNormal.y, edge.z * faceNormal.x - edge.x * faceNormal.z,
                           edge.x * faceNormal.y - edge.y * faceNormal.x};
        const f32 inverseLength =
            1.0f / std::sqrt((sideDirection.y * sideDirection.y + sideDirection.x * sideDirection.x) +
                             sideDirection.z * sideDirection.z);

        sideDirection = {inverseLength * sideDirection.x, inverseLength * sideDirection.y,
                         inverseLength * sideDirection.z};

        const Vec3 worldDirection = rotateDirection(frameA, sideDirection);
        ClipPlane& plane = planes[count++];

        plane.n = worldDirection;
        plane.d = ((worldDirection.y * frameA.t.y + worldDirection.x * frameA.t.x) + worldDirection.z * frameA.t.z) +
                  ((sideDirection.y * previousPoint.y + sideDirection.x * previousPoint.x) +
                   sideDirection.z * previousPoint.z);
        previousPoint = currentPoint;
    }

    return count;
}

namespace {

// 0x8BA5A0: B's face most opposed to the plane's normal (in B's frame; the first of equals)
u32 incidentFace(const Frame& frameB, const Polytope& polytopeB, Vec3 normal) {
    const Vec3 local{(normal.y * frameB.r0.y + normal.x * frameB.r0.x) + normal.z * frameB.r0.z,
                     (frameB.r1.y * normal.y + frameB.r1.x * normal.x) + frameB.r1.z * normal.z,
                     (frameB.r2.y * normal.y + frameB.r2.x * normal.x) + frameB.r2.z * normal.z};

    auto alongNormal = [&](u32 i) {
        const Vec3 faceNormal = polytopeB.faces[i].normal;
        return (faceNormal.y * local.y + faceNormal.x * local.x) + faceNormal.z * local.z;
    };

    u32 best = 0;
    f32 least = alongNormal(0);

    for (u32 i = 1; i < polytopeB.faceCount; i++) {
        const f32 along = alongNormal(i);

        if (along < least) {
            least = along;
            best = i;
        }
    }

    return best;
}

// 0x893BC0: an edge pair's contact: the closest points of the two edges (in the world; the
// segments' parameters clamped as Eberly's), the normal A's edge × B's normalised, turned out of
// A by its two faces' normals; the separation the closest points' distance squared, negated
u32 edgeContact(Contact* out, u32 maxContacts, const Frame& frameA, const Polytope& polytopeA, const Frame& frameB,
                const Polytope& polytopeB, const SatResult& axis) {
    if (maxContacts == 0) return 0;

    const PolytopeEdge& edgeA = polytopeA.edges[axis.a];
    const PolytopeEdge& edgeB = polytopeB.edges[axis.b];
    const Vec3 faceNormalA0 = polytopeA.faces[edgeA.f0].normal;
    const Vec3 faceNormalA1 = polytopeA.faces[edgeA.f1].normal;
    const Vec3 startA = transformPoint(frameA, polytopeA.points[edgeA.v0]);
    const Vec3 startB = transformPoint(frameB, polytopeB.points[edgeB.v0]);
    const Vec3 endA = transformPoint(frameA, polytopeA.points[edgeA.v1]);
    const Vec3 endB = transformPoint(frameB, polytopeB.points[edgeB.v1]);
    const Vec3 directionA{endA.x - startA.x, endA.y - startA.y, endA.z - startA.z};
    const Vec3 directionB{endB.x - startB.x, endB.y - startB.y, endB.z - startB.z};
    const Vec3 startOffset{startA.x - startB.x, startA.y - startB.y, startA.z - startB.z};

    // Eberly's a, b, e, c, f: the dot products of the edges' directions with each other and with the start offset
    const f32 lengthSquaredA =
        (directionA.y * directionA.y + directionA.x * directionA.x) + directionA.z * directionA.z;
    const f32 directionDot = (directionB.y * directionA.y + directionB.x * directionA.x) + directionB.z * directionA.z;
    const f32 lengthSquaredB =
        (directionB.y * directionB.y + directionB.x * directionB.x) + directionB.z * directionB.z;
    const f32 offsetDotA = (directionA.y * startOffset.y + directionA.x * startOffset.x) + directionA.z * startOffset.z;
    const f32 offsetDotB = (directionB.y * startOffset.y + directionB.x * startOffset.x) + directionB.z * startOffset.z;
    const f32 denominator = lengthSquaredB * lengthSquaredA - directionDot * directionDot;

    f32 numeratorA;
    f32 denominatorA;
    f32 numeratorB;
    f32 denominatorB;

    if (std::fabs(denominator) <= lengthSquaredA * kEdgeParallelEpsilon) {
        numeratorA = 0.0f;
        denominatorA = lengthSquaredB;
        numeratorB = offsetDotB;
        denominatorB = lengthSquaredB;
    } else {
        numeratorA = offsetDotB * directionDot - offsetDotA * lengthSquaredB;
        numeratorB = offsetDotB * lengthSquaredA - offsetDotA * directionDot;
        denominatorA = denominator;
        denominatorB = denominator;

        if (numeratorA < 0.0f) {
            numeratorA = 0.0f;
            numeratorB = offsetDotB;
            denominatorB = lengthSquaredB;
        } else if (denominator < numeratorA) {
            numeratorA = denominator;
            numeratorB = offsetDotB + directionDot;
            denominatorB = lengthSquaredB;
        }
    }

    f32 parameterA = 1.0f;
    f32 parameterB = 0.0f;

    if (numeratorB < 0.0f) {
        const f32 reach = -offsetDotA;

        parameterA = clampToEdge(reach, lengthSquaredA);
    } else if (denominatorB < numeratorB) {
        parameterB = 1.0f;

        const f32 reach = directionDot + -offsetDotA;

        parameterA = clampToEdge(reach, lengthSquaredA);
    } else {
        parameterA = numeratorA / denominatorA;
        parameterB = numeratorB / denominatorB;
    }

    const Vec3 alongA{directionA.x * parameterA, directionA.y * parameterA, directionA.z * parameterA};
    const Vec3 alongB{directionB.x * parameterB, directionB.y * parameterB, directionB.z * parameterB};
    const Vec3 closestOffset{(alongA.x + startOffset.x) - alongB.x, (alongA.y + startOffset.y) - alongB.y,
                             (alongA.z + startOffset.z) - alongB.z};
    Vec3 normal{directionB.z * directionA.y - directionB.y * directionA.z,
                directionB.x * directionA.z - directionB.z * directionA.x,
                directionB.y * directionA.x - directionB.x * directionA.y};
    const f32 inverseLength = 1.0f / std::sqrt((normal.y * normal.y + normal.x * normal.x) + normal.z * normal.z);

    normal = {inverseLength * normal.x, inverseLength * normal.y, inverseLength * normal.z};

    // A's two faces' normals in the world, summed
    const Vec3 worldNormal0 = rotateDirection(frameA, faceNormalA0);
    const Vec3 worldNormal1 = rotateDirection(frameA, faceNormalA1);
    const Vec3 turned{(worldNormal1.x + worldNormal0.x) * normal.x, (worldNormal1.y + worldNormal0.y) * normal.y,
                      (worldNormal1.z + worldNormal0.z) * normal.z};

    if ((turned.y + turned.x) + turned.z < 0.0f) normal = {-normal.x, -normal.y, -normal.z};

    Contact& contact = out[0];

    contact.normal = normal;
    contact.separation =
        -((closestOffset.y * closestOffset.y + closestOffset.x * closestOffset.x) + closestOffset.z * closestOffset.z);
    contact.pointA = {alongA.x + startA.x, alongA.y + startA.y, alongA.z + startA.z};
    contact.featureId = 0;
    contact.pointB = {alongB.x + startB.x, alongB.y + startB.y, alongB.z + startB.z};
    contact.key = kConvexKey;

    return 1;
}

// 0x894190: the reference face `referenceFaceIndex` of A against B: its plane in the world; B's incident face
// (0x8BA5A0) into the world (0x893A20); A's face's side planes (0x8934F0); the clip (0x90F920); the
// points below the plane, their separations (0x90FDF0), the points within 1e−4 of an earlier one
// dropped (0x9102F0), four kept (0x90FED0) when `reduce` and more remain (0x90FC70). `swapped`:
// A is the pair's B (the normal negated, the points exchanged)
u32 faceContacts(Contact* out, u32 maxContacts, const Frame& frameA, const Polytope& polytopeA, const Frame& frameB,
                 const Polytope& polytopeB, u32 referenceFaceIndex, bool reduce, bool swapped) {
    const PolytopeFace& referenceFace = polytopeA.faces[referenceFaceIndex];
    const Vec3 faceNormal = referenceFace.normal;
    const Vec3 worldNormal = rotateDirection(frameA, faceNormal);
    const f32 worldOffset =
        ((frameA.t.y * worldNormal.y + frameA.t.x * worldNormal.x) + frameA.t.z * worldNormal.z) + referenceFace.offset;
    const u32 incidentFaceIndex = incidentFace(frameB, polytopeB, worldNormal);

    // 0x893A20: the incident face's points in the world
    ClipPoint incidentPoints[kClipMax];
    u32 pointCount = 0;
    {
        const PolytopeFace& incident = polytopeB.faces[incidentFaceIndex];

        for (u32 k = 0; k < incident.count; k++) {
            const Vec3 worldPoint = transformPoint(frameB, polytopeB.points[polytopeB.indices[incident.first + k]]);
            ClipPoint& clipPoint = incidentPoints[pointCount++];

            clipPoint.x = worldPoint.x;
            clipPoint.y = worldPoint.y;
            clipPoint.z = worldPoint.z;
            const u32 sideCode = (swapped ? kFeatureSwappedSide : 0u) + kFeatureSideBase;
            const u32 pointCode = (k & kFeaturePointMask) | (sideCode << kFeatureSideShift);
            const u32 withIncidentFace = (pointCode << kFeatureFaceShift) | (incidentFaceIndex & kFeatureFaceMask);

            clipPoint.w = (withIncidentFace << kFeatureFaceShift) | (referenceFaceIndex & kFeatureFaceMask);
        }
    }

    // 0x8934F0: the side planes of A's face
    ClipPlane sidePlanes[kClipMax];
    const u32 sidePlaneCount = polytopeSidePlanes(sidePlanes, frameA, polytopeA, referenceFaceIndex);

    pointCount = clipPolygon(incidentPoints, pointCount, sidePlanes, sidePlaneCount);

    // 0x90FC70 against the reference plane
    f32 separations[kClipMax];
    const u32 keptCount = filterClipped(separations, incidentPoints, pointCount, {worldNormal, worldOffset}, reduce);
    u32 count = 0;

    for (u32 i = 0; i < keptCount; i++) {
        if (maxContacts <= count) return count;

        const ClipPoint& point = incidentPoints[i];
        const f32 separation = separations[i];
        const Vec3 onA{point.x - worldNormal.x * separation, point.y - worldNormal.y * separation,
                       point.z - worldNormal.z * separation};
        Contact& contact = out[count++];

        if (!swapped) {
            contact.normal = worldNormal;
            contact.pointA = onA;
            contact.pointB = {point.x, point.y, point.z};
        } else {
            contact.normal = {-worldNormal.x, -worldNormal.y, -worldNormal.z};
            contact.pointA = {point.x, point.y, point.z};
            contact.pointB = onA;
        }

        contact.separation = separation;
        contact.featureId = 0;
        contact.key = kConvexKey;
    }

    return count;
}

}  // namespace

u32 polytopeContacts(Contact* out, u32 maxContacts, const Frame& frameA, const Polytope& polytopeA, const Frame& frameB,
                     const Polytope& polytopeB, const SatResult& axis, bool reduce) {
    // 0x893B30
    switch (axis.type) {
        case 0:
            return faceContacts(out, maxContacts, frameA, polytopeA, frameB, polytopeB, u32(axis.a), reduce, false);
        case 1:
            return faceContacts(out, maxContacts, frameB, polytopeB, frameA, polytopeA, u32(axis.b), reduce, true);
        case 2:
            return edgeContact(out, maxContacts, frameA, polytopeA, frameB, polytopeB, axis);
        default:
            return 0;
    }
}

namespace {

// 0x92CAB0: the faces against the segment: each face's plane in the world, the segment's nearer
// end's distance (MINPS); the first positive one ends the search, else the largest
struct FaceAxis {
    f32 separation = kLowestSeparation;
    i32 face = -1;
};

FaceAxis segmentFaceAxis(const Frame& frame, const Polytope& polytope, V4 segmentStart, V4 segmentEnd) {
    FaceAxis best;

    for (u32 i = 0; i < polytope.faceCount; i++) {
        const PolytopeFace& polytopeFace = polytope.faces[i];
        const V4 normal = mulRows(frame.rotation(), V4::from(polytopeFace.normal));
        const f32 offset = dot3(frame.t, normal) + polytopeFace.offset;
        const f32 startDistance = dot3(segmentStart, normal) - offset;
        const f32 endDistance = dot3(segmentEnd, normal) - offset;
        const f32 nearer = startDistance < endDistance ? startDistance : endDistance;

        if (0.0f < nearer) return {nearer, i32(i)};
        if (best.separation < nearer) best = {nearer, i32(i)};
    }

    return best;
}

// 0x92C770: the edges against the segment, in the polytope's frame: an edge whose two faces'
// normals lie on either side of the segment's direction u (their products with u multiplied
// below −1e−6) gives the axis (the edge × the segment, normalised; none below 0.001 long), turned
// out by the faces' normals, and the separation along it from the edge's first point to the
// segment's first end; the first positive one ends the search, else the largest
struct EdgeAxis {
    f32 separation = kLowestSeparation;
    i32 edge = -1;
    i32 segmentEdge = -1;
};

EdgeAxis segmentEdgeAxis(const Frame& frame, const Polytope& polytope, V4 segmentStart, V4 segmentEnd) {
    const V4 localStart = rowDots(frame.rotation(), segmentStart - frame.t);
    const V4 localEnd = rowDots(frame.rotation(), segmentEnd - frame.t);
    const V4 segmentDirection = localEnd - localStart;
    const V4 unitDirection = (kOne / sqrt4(dot4(segmentDirection, segmentDirection))) * segmentDirection;
    const f32 crossing = kEdgeCrossingLimit;  // 0xD251B0: −1e−6
    EdgeAxis best;

    for (u32 i = 0; i < polytope.edgeCount; i++) {
        const PolytopeEdge& edge = polytope.edges[i];
        const V4 normal0 = V4::from(polytope.faces[edge.f0].normal);
        const V4 normal1 = V4::from(polytope.faces[edge.f1].normal);

        if (!(dot3(normal1, unitDirection) * dot3(normal0, unitDirection) < crossing)) continue;

        const V4 segmentReverse = localStart - localEnd;
        const V4 edgeStart = V4::from(polytope.points[edge.v0]);
        const V4 crossed = cross4(edgeStart - V4::from(polytope.points[edge.v1]), segmentReverse);
        const V4 length = sqrt4(dot4(crossed, crossed));
        f32 separation = kLowestSeparation;

        // 0xCB28B0: 0.001, the shortest edge × segment axis taken (a named constant here changed the register
        // allocation of segmentAxis, which inlines this)
        if (!(length.x < std::bit_cast<f32>(0x3A83126Fu))) {
            V4 axis = crossed / length;

            if (dot3(normal1 + normal0, axis) < 0.0f) axis = -axis;

            separation = dot3(localStart, axis) - dot3(axis, edgeStart);
        }

        if (0.0f < separation) return {separation, i32(i), 0};
        if (best.separation < separation) best = {separation, i32(i), 0};
    }

    return best;
}

}  // namespace

u32 clipSegment(SegmentPoint clipped[2], const SegmentPoint segment[2], V4 planeNormal, f32 planeDistance) {
    const f32 d0 = dot3(planeNormal, segment[0].p) - planeDistance;
    const f32 d1 = dot3(planeNormal, segment[1].p) - planeDistance;
    u32 count = 0;

    if (d0 <= 0.0f) clipped[count++] = segment[0];
    if (d1 <= 0.0f) clipped[count++] = segment[1];

    if (d1 * d0 < 0.0f) {
        const f32 t = d0 / (d0 - d1);

        clipped[count].p = (segment[1].p - segment[0].p) * V4::splat(t) + segment[0].p;
        clipped[count].feature = 0.0f < d0 ? segment[0].feature : segment[1].feature;
        count++;
    }

    return count;
}

u32 clipSegmentByPlanes(SegmentPoint points[2], const ClipPlane* planes, u32 planeCount) {
    SegmentPoint clipped[2];
    u32 count = 2;

    for (u32 k = 0; k < planeCount; k++) {
        const V4 planeNormal = V4::from(planes[k].n);
        const f32 planeDistance = planes[k].d;

        if (count == 1) {
            if (0.0f < dot3(points[0].p, planeNormal) - planeDistance) count = 0;
        } else if (count == 2) {
            count = clipSegment(clipped, points, planeNormal, planeDistance);
            points[0] = clipped[0];
            points[1] = clipped[1];
        }
    }

    return count;
}

SegmentAxis segmentAxis(const Frame& frame, const Polytope& polytope, V4 segmentStart, V4 segmentEnd) {
    // 0x92C5D0
    const FaceAxis face = segmentFaceAxis(frame, polytope, segmentStart, segmentEnd);

    if (0.0f < face.separation) return {0, face.face, -1, face.separation};

    const EdgeAxis edge = segmentEdgeAxis(frame, polytope, segmentStart, segmentEnd);
    const f32 biased = face.separation * kFaceBiasScale + kFaceBiasOffset;

    if (0.0f < edge.separation || biased < edge.separation) return {2, edge.edge, edge.segmentEdge, edge.separation};

    return {0, face.face, -1, face.separation};
}

u32 segmentFaceContacts(Contact* out, const Frame& frame, const Polytope& polytope, const V4 segment[2], V4 radius,
                        u32 face, bool swapped) {
    // 0x92C0D0: the face's plane in the world, the segment clipped by its side planes (0x8934F0;
    // nothing left, no contact), each point on or below the plane a contact: the separation (its
    // distance) − r, on the polytope the point taken onto the plane, on the capsule the point − r·n
    const PolytopeFace& polytopeFace = polytope.faces[face];
    const V4 normal = mulRows(frame.rotation(), V4::from(polytopeFace.normal));
    const f32 planeOffset = dot3(frame.t, normal) + polytopeFace.offset;
    ClipPlane sidePlanes[kClipMax];
    const u32 sidePlaneCount = polytopeSidePlanes(sidePlanes, frame, polytope, face);
    SegmentPoint points[2] = {{segment[0].masked(), kSegmentFirstEndFeature | (face & kFeatureFaceMask)},
                              {segment[1].masked(), kSegmentSecondEndFeature | (face & kFeatureFaceMask)}};
    const u32 clippedCount = clipSegmentByPlanes(points, sidePlanes, sidePlaneCount);
    u32 contactCount = 0;

    for (u32 i = 0; i < clippedCount; i++) {
        const V4 point = points[i].p;
        const f32 distance = dot3(normal, point) - planeOffset;

        if (!(distance <= 0.0f)) continue;

        const V4 onPlane = point - V4::splat(distance) * normal;
        const V4 onCapsule = point - radius * normal;
        Contact& contact = out[contactCount++];

        contact.normal = swapped ? (-normal).xyz() : normal.xyz();
        contact.separation = distance - radius.x;
        contact.pointA = swapped ? onCapsule.xyz() : onPlane.xyz();
        contact.featureId = 0;
        contact.pointB = swapped ? onPlane.xyz() : onCapsule.xyz();
        contact.key = kConvexKey;
    }

    return contactCount;
}

u32 segmentEdgeContact(Contact* out, const Frame& frame, const Polytope& polytope, const V4 segment[2], V4 radius,
                       u32 edgeIndex, bool swapped) {
    // 0x92BB30: the closest points of the edge and the segment (the clamped parameters as
    // Eberly's, parallel when |a·e − b²| ≤ a·1e−5), the normal the edge × the segment normalised,
    // turned out by the edge's two faces' normals; the separation −(d² + r), d the closest points'
    // distance, squared where its depth is d + r (known-bugs.md #99)
    const PolytopeEdge& edge = polytope.edges[edgeIndex];
    const V4 normal0 = mulRows(frame.rotation(), V4::from(polytope.faces[edge.f0].normal));
    const V4 normal1 = mulRows(frame.rotation(), V4::from(polytope.faces[edge.f1].normal));
    const V4 edgeStart = frame.apply(V4::from(polytope.points[edge.v0]));
    const V4 edgeEnd = frame.apply(V4::from(polytope.points[edge.v1]));
    const V4 edgeDirection = edgeEnd - edgeStart;
    const V4 segmentDirection = segment[1] - segment[0];
    const V4 startOffset = edgeStart - segment[0];

    // Eberly's a, b, e, c, f: the dot products of the directions with each other and with the start offset
    const f32 edgeLengthSquared = dot3(edgeDirection, edgeDirection);
    const f32 directionDot = dot3(segmentDirection, edgeDirection);
    const f32 segmentLengthSquared = dot3(segmentDirection, segmentDirection);
    const f32 edgeOffsetDot = dot3(edgeDirection, startOffset);
    const f32 segmentOffsetDot = dot3(segmentDirection, startOffset);
    const f32 denominator = segmentLengthSquared * edgeLengthSquared - directionDot * directionDot;

    f32 numeratorEdge;
    f32 denominatorEdge;
    f32 numeratorSegment;
    f32 denominatorSegment;

    if (std::fabs(denominator) <= edgeLengthSquared * kEdgeParallelEpsilon) {
        numeratorEdge = 0.0f;
        denominatorEdge = segmentLengthSquared;
        numeratorSegment = segmentOffsetDot;
        denominatorSegment = segmentLengthSquared;
    } else {
        numeratorEdge = segmentOffsetDot * directionDot - edgeOffsetDot * segmentLengthSquared;
        numeratorSegment = segmentOffsetDot * edgeLengthSquared - edgeOffsetDot * directionDot;
        denominatorEdge = denominator;
        denominatorSegment = denominator;

        if (numeratorEdge < 0.0f) {
            numeratorEdge = 0.0f;
            numeratorSegment = segmentOffsetDot;
            denominatorSegment = segmentLengthSquared;
        } else if (denominator < numeratorEdge) {
            numeratorEdge = denominator;
            numeratorSegment = segmentOffsetDot + directionDot;
            denominatorSegment = segmentLengthSquared;
        }
    }

    f32 edgeParameter;
    f32 segmentParameter;

    if (numeratorSegment < 0.0f) {
        segmentParameter = 0.0f;

        const f32 reach = -edgeOffsetDot;

        edgeParameter = clampToEdge(reach, edgeLengthSquared);
    } else if (denominatorSegment < numeratorSegment) {
        segmentParameter = 1.0f;

        const f32 reach = -edgeOffsetDot + directionDot;

        edgeParameter = clampToEdge(reach, edgeLengthSquared);
    } else {
        edgeParameter = numeratorEdge / denominatorEdge;
        segmentParameter = numeratorSegment / denominatorSegment;
    }

    const V4 alongSegment = segmentDirection * V4::splat(segmentParameter);
    const V4 alongEdge = edgeDirection * V4::splat(edgeParameter);
    const V4 crossed = cross4(edgeDirection, segmentDirection);
    const V4 closestOffset = (alongEdge + startOffset) - alongSegment;
    V4 normal = (kOne / sqrt4(dot4(crossed, crossed))) * crossed;

    if (dot3(normal1 + normal0, normal) < 0.0f) normal = -normal;

    const V4 onEdge = alongEdge + edgeStart;
    const V4 onCapsule = (alongSegment + segment[0]) - radius * normal;
    Contact& contact = out[0];

    contact.normal = swapped ? (-normal).xyz() : normal.xyz();
    contact.separation = -(dot3(closestOffset, closestOffset) + radius.x);
    contact.pointA = swapped ? onCapsule.xyz() : onEdge.xyz();
    contact.featureId = 0;
    contact.pointB = swapped ? onEdge.xyz() : onCapsule.xyz();
    contact.key = kConvexKey;

    return 1;
}

}  // namespace LyN::MotionLibrary
