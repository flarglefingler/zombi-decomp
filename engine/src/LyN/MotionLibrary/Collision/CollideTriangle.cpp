#include "MotionLibrary/Collision/CollideTriangle.h"

#include <cmath>

#include "MotionLibrary/Collision/Polytope.h"
#include "MotionLibrary/Collision/PolytopeContacts.h"

// CollideTriangle (source): one triangle of a mesh against a box, a capsule, a hull or a sphere, and the point of a
// triangle nearest to a given point: the leaves of the mesh-against-shape collisions.
//   - collideTriangleBox / collideTriangleHull: the triangle as a polytope (two faces, three edges) against the shape's
//     polytope: the box's goes through the SIMD separating axis and contacts, the hull's through scalar copies of them.
//   - collideTriangleCapsule (with closestSegmentEdge, segmentPiercesTriangle, crossing, sameSide): the capsule's
//     segment against the triangle's plane, its edges and its inside.
//   - collideTriangleSphere, closestPointOnTriangle: the sphere's one contact, and the triangle's Voronoi regions.
// Was: collide_triangle_box.cpp, collide_triangle_capsule.cpp, collide_triangle_hull.cpp, collide_triangle_sphere.cpp,
// closest_point_triangle.cpp.
// Specified by docs/formats/motion_library.md 8.4 (the polytope routines, the hull-triangle and capsule-triangle
// entries). The header lists each routine's address.

namespace LyN::MotionLibrary {

namespace {

// The triangle's faces' points (0xCB27B0) and edges (0xDB5914): the face n (points 0, 1, 2) and the face -n (points 2,
// 1, 0), then the edges 0-1, 1-2 and 2-0, each with the two faces it joins (the hull routine's identical copy of these
// two tables was removed when the files were folded: collideTriangleHull below uses these)
constexpr u16 kTriangleIndices[6] = {0, 1, 2, 2, 1, 0};

// {first point, second point, first face, second face}
constexpr PolytopeEdge kTriangleEdges[3] = {{0, 1, 0, 1}, {1, 2, 0, 1}, {2, 0, 0, 1}};

// 0xCB28A0: the triangle's edges' tolerance, and the parallel test's factor
constexpr f32 kInsideTolerance = 9.9999997e-06f;
constexpr f32 kTinyNormal = 9.9999997e-07f;  // 0xD251B0
constexpr f32 kFloatMax = 3.4028235e38f;     // 0xCB2290

// The separating axis' type (SatResult::type) the hull routine's scalar copy returns (0x922610; 0x8B86B0 for the
// codes)
constexpr i32 kTriangleAxisFaceOfA = 0;    // A's face is the axis
constexpr i32 kTriangleAxisFaceOfB = 1;    // B's face is the axis
constexpr i32 kTriangleAxisSeparated = 3;  // the shapes are apart along a face

// 0x922610: A's separation beats B's when B's x 0.98 + 0.01 is below it (the bias toward A's faces)
constexpr f32 kFaceBiasScale = 0.98f;
constexpr f32 kFaceBiasOffset = 0.01f;

// 0x9217F0: the feature ids of the incident face's points. [I] The layout is read from the code: bits 0 to 11 the
// reference face, 12 to 23 the incident face, 24 to 29 the point's index in the incident face, 30 and up the kind (2,
// plus 4 when the pair is swapped)
constexpr u32 kFeaturePointMask = 0x3F;               // the point's index in the incident face (6 bits)
constexpr u32 kFeatureKindShift = 6;                  // [I] the kind's place above the point index
constexpr u32 kFeatureFaceShift = 12;                 // one face index's width
constexpr u32 kFeatureKindIncident = 2u;              // [I] the kind of a point of the incident face
constexpr u32 kFeatureKindSwappedBit = 4u;            // [I] added to the kind when the contacts go from B to A
constexpr u32 kHullTriangleContactKey = 0xFFFF0000u;  // [I] the key the hull routine's contacts carry

}  // namespace

u32 collideTriangleBox(const ShapeBox& box, const Frame& boxFrame, Vec3 vertexA, Vec3 vertexB, Vec3 vertexC,
                       Contact* contacts, u32 maxContacts, bool reduce, bool edges) {
    // 0x8B8830: the box
    const BoxPolytope boxPolytope(box.halfExtents);

    // The triangle: its normal (b − a) × (c − a) normalised, its two faces
    Vec3 normal{
        (vertexC.z - vertexA.z) * (vertexB.y - vertexA.y) - (vertexC.y - vertexA.y) * (vertexB.z - vertexA.z),
        (vertexC.x - vertexA.x) * (vertexB.z - vertexA.z) - (vertexC.z - vertexA.z) * (vertexB.x - vertexA.x),
        (vertexC.y - vertexA.y) * (vertexB.x - vertexA.x) - (vertexC.x - vertexA.x) * (vertexB.y - vertexA.y),
    };
    const f32 inverseLength = 1.0f / std::sqrt((normal.y * normal.y + normal.x * normal.x) + normal.z * normal.z);

    normal = {normal.x * inverseLength, normal.y * inverseLength, normal.z * inverseLength};

    const Vec3 flippedNormal{-normal.x, -normal.y, -normal.z};
    const Vec3 trianglePoints[3] = {vertexA, vertexB, vertexC};
    const PolytopeFace triangleFaces[2] = {
        {normal, (normal.y * vertexA.y + normal.x * vertexA.x) + normal.z * vertexA.z, 3, 0},
        {flippedNormal, (flippedNormal.y * vertexA.y + flippedNormal.x * vertexA.x) + flippedNormal.z * vertexA.z, 3,
         3},
    };
    Polytope trianglePolytope{trianglePoints, triangleFaces, kTriangleEdges, kTriangleIndices, 3, 2, 3};

    const Frame identity;
    const SatResult axis = querySat(boxFrame, boxPolytope.polytope, identity, trianglePolytope, edges);

    return polytopeContacts(contacts, maxContacts, boxFrame, boxPolytope.polytope, identity, trianglePolytope, axis,
                            reduce);
}

namespace {

bool allLessXyz(V4 a, V4 b) { return a.x < b.x && a.y < b.y && a.z < b.z; }

bool allLessEqualXyzw(V4 a, V4 b) { return a.x <= b.x && a.y <= b.y && a.z <= b.z && a.w <= b.w; }

// The triangle as the routines take it: its points, its edges (b − a, c − b, a − c) and its unit
// normal (the dispatcher's [EBP−0x80] block; the edges with their start points are its other one)
struct Triangle {
    V4 points[3];
    V4 edges[3];
    V4 normal;
};

// The closest points of a segment and an edge, and the squared distance between them
struct SegmentEdge {
    V4 onSegment, onEdge;
    f32 squaredDistance = 0;
};

// The closest points of the segment p0 + s·d (s in [0, 1]) and the edge q + t·e (t in [0, 1]), as
// both 0x8B9000 and 0x8B9630 compute them: the unclamped solution's numerators b·f − c·e and
// a·f − c·b over a·e − b² (the segment's s first clamped, then the edge's t, s recomputed when t
// was), the parallel case (|a·e − b²| ≤ a·1e−5) with s = 0
//
// The letters of that description are, in the code: a = segmentLengthSquared, e = edgeLengthSquared,
// b = segmentEdgeDot, c = segmentOffsetDot, f = edgeOffsetDot (the offset r = p0 − q).
SegmentEdge closestSegmentEdge(V4 segmentStart, V4 segmentDirection, V4 edgeStart, V4 edgeDirection) {
    const V4 segmentLengthSquared = dot4(segmentDirection, segmentDirection);
    const V4 parallelTolerance = dot4(segmentDirection, segmentDirection) * V4::splat(kInsideTolerance);
    const V4 segmentEdgeDot = dot4(segmentDirection, edgeDirection);
    const V4 offset = segmentStart - edgeStart;
    const V4 edgeLengthSquared = dot4(edgeDirection, edgeDirection);
    const V4 segmentOffsetDot = dot4(offset, segmentDirection);
    const V4 edgeOffsetDot = dot4(offset, edgeDirection);
    const V4 determinant = segmentLengthSquared * edgeLengthSquared - segmentEdgeDot * segmentEdgeDot;

    V4 segmentNumerator;
    V4 edgeNumerator;
    V4 segmentDenominator;
    V4 edgeDenominator;
    const V4 absDeterminant = abs4(determinant);

    if (absDeterminant.x <= parallelTolerance.x && absDeterminant.y <= parallelTolerance.y &&
        absDeterminant.z <= parallelTolerance.z && absDeterminant.w <= parallelTolerance.w) {
        segmentNumerator = V4::splat(0.0f);
        edgeNumerator = edgeOffsetDot;
        segmentDenominator = edgeLengthSquared;
        edgeDenominator = edgeLengthSquared;
    } else {
        segmentNumerator = edgeOffsetDot * segmentEdgeDot - segmentOffsetDot * edgeLengthSquared;
        edgeNumerator = segmentLengthSquared * edgeOffsetDot - segmentOffsetDot * segmentEdgeDot;
        edgeDenominator = determinant;
        segmentDenominator = determinant;

        if (allLessXyz(segmentNumerator, V4::splat(0.0f))) {
            segmentNumerator = V4::splat(0.0f);
            edgeNumerator = edgeOffsetDot;
            edgeDenominator = edgeLengthSquared;
        } else if (allLessXyz(determinant, segmentNumerator)) {
            segmentNumerator = determinant;
            edgeNumerator = edgeOffsetDot + segmentEdgeDot;
            edgeDenominator = edgeLengthSquared;
        }
    }

    V4 segmentParameter;
    V4 edgeParameter;
    const V4 zero = V4::splat(0.0f);
    const V4 one = V4::splat(1.0f);

    if (allLessXyz(edgeNumerator, zero)) {
        edgeParameter = zero;

        const V4 negatedOffsetDot = -segmentOffsetDot;

        if (allLessXyz(negatedOffsetDot, zero)) {
            segmentParameter = zero;
        } else if (allLessXyz(segmentLengthSquared, negatedOffsetDot)) {
            segmentParameter = one;
        } else {
            segmentParameter = negatedOffsetDot / segmentLengthSquared;
        }
    } else if (allLessXyz(edgeDenominator, edgeNumerator)) {
        edgeParameter = one;

        const V4 endNumerator = -segmentOffsetDot + segmentEdgeDot;

        if (allLessXyz(endNumerator, zero)) {
            segmentParameter = zero;
        } else if (allLessXyz(segmentLengthSquared, endNumerator)) {
            segmentParameter = one;
        } else {
            segmentParameter = endNumerator / segmentLengthSquared;
        }
    } else {
        segmentParameter = segmentNumerator / segmentDenominator;
        edgeParameter = edgeNumerator / edgeDenominator;
    }

    const V4 segmentStep = segmentDirection * segmentParameter;
    const V4 edgeStep = edgeDirection * edgeParameter;
    SegmentEdge result;

    result.onSegment = segmentStart + segmentStep;
    result.onEdge = edgeStep + edgeStart;

    const V4 gap = (offset + segmentStep) - edgeStep;
    result.squaredDistance = dot3(gap, gap);

    return result;
}

// 0x8D9BF0: whether the segment p0 + s·d pierces the triangle (Möller–Trumbore along the unit
// direction, barycentric tolerance `tolerance`, 0 ≤ t ≤ |d|)
bool segmentPiercesTriangle(V4 segmentStart, V4 segmentDirection, const Triangle& triangle, f32 tolerance) {
    const V4 unitDirection = (V4::splat(1.0f) / sqrt4(dot4(segmentDirection, segmentDirection))) * segmentDirection;
    const V4 edgeAC = triangle.points[2] - triangle.points[0];
    const V4 edgeAB = triangle.points[1] - triangle.points[0];
    const V4 directionCross = cross4(unitDirection, edgeAC);
    const V4 determinant = dot4(directionCross, edgeAB);

    if (determinant.x == 0.0f && determinant.y == 0.0f && determinant.z == 0.0f && determinant.w == 0.0f) return false;

    const V4 inverseDeterminant = (V4::splat(1.0f) / determinant).masked();
    const V4 offsetFromA = segmentStart - triangle.points[0];
    const V4 barycentricU = dot4(offsetFromA, directionCross) * inverseDeterminant;
    const V4 lowerBound = V4::splat(-tolerance);
    const V4 upperBound = V4::splat(tolerance) + V4::splat(1.0f);

    if (allLessXyz(barycentricU, lowerBound)) return false;
    if (allLessXyz(upperBound, barycentricU)) return false;

    const V4 offsetCross = cross4(offsetFromA, edgeAB);
    const V4 barycentricV = dot4(offsetCross, unitDirection) * inverseDeterminant;

    if (allLessXyz(barycentricV, lowerBound)) return false;
    if (allLessXyz(upperBound, barycentricV + barycentricU)) return false;

    const V4 segmentLengthSquared = dot4(segmentDirection, segmentDirection);
    const V4 distanceAlongDirection = dot4(edgeAC, offsetCross) * inverseDeterminant;

    return allLessEqualXyzw(V4::splat(0.0f), distanceAlongDirection) &&
           allLessEqualXyzw(distanceAlongDirection * distanceAlongDirection, segmentLengthSquared);
}

// One capsule contact (feature id 0): the normal and the points go from the mesh's frame into the world
void writeContact(Contact& contact, V4 normal, f32 separation, V4 pointOnMesh, V4 pointOnCapsule, const Frame& mesh,
                  u32 key) {
    contact.normal = mulRows(mesh.rotation(), normal).xyz();
    contact.separation = separation;
    contact.pointA = mesh.apply(pointOnMesh).xyz();
    contact.featureId = 0;
    contact.pointB = mesh.apply(pointOnCapsule).xyz();
    contact.key = key;
}

// The unit direction p − q, or the triangle's normal when every component is within 1e−6
V4 directionOrFallback(V4 vector, V4 fallback) {
    const V4 magnitude = abs4(vector);
    const V4 tinyLimit = V4::splat(kTinyNormal);

    if (allLessEqualXyzw(magnitude, tinyLimit)) return fallback;

    return (V4::splat(1.0f) / sqrt4(dot4(vector, vector))) * vector;
}

// 0x8B9000: the segment crosses the triangle's plane
u32 crossing(const CapsuleSegment& segment, f32 radius, const V4 endDistances[2], const Triangle& triangle,
             const Frame& mesh, Contact* contacts, u32 key) {
    V4 bestSquaredDistance = V4::splat(kFloatMax);
    V4 nearestOnSegment;
    V4 nearestOnEdge;

    for (int k = 0; k < 3; k++) {
        const SegmentEdge closest = closestSegmentEdge(segment.p0, segment.d, triangle.points[k], triangle.edges[k]);

        if (allLessXyz(V4::splat(closest.squaredDistance), bestSquaredDistance)) {
            bestSquaredDistance = V4::splat(closest.squaredDistance);
            nearestOnSegment = closest.onSegment;
            nearestOnEdge = closest.onEdge;
        }
    }

    V4 capsulePoint;
    V4 meshPoint;
    V4 normal;
    f32 separation;
    const V4 radiusVector = V4::splat(radius);

    if (segmentPiercesTriangle(segment.p0, segment.d, triangle, kInsideTolerance)) {
        // The end nearest the plane, projected on it, when nearer than the edges
        capsulePoint = nearestOnSegment;
        meshPoint = nearestOnEdge;

        const V4 segmentEnds[2] = {segment.p0, segment.p1};

        for (int i = 0; i < 2; i++) {
            const V4 squaredDistance = endDistances[i] * endDistances[i];

            if (!allLessXyz(squaredDistance, bestSquaredDistance)) continue;

            meshPoint = segmentEnds[i] - triangle.normal * endDistances[i];
            capsulePoint = segmentEnds[i];
            bestSquaredDistance = squaredDistance;
        }

        const V4 pointToMesh = meshPoint - capsulePoint;
        normal = directionOrFallback(pointToMesh, triangle.normal);

        const V4 distance = sqrt4(dot4(pointToMesh, pointToMesh));
        separation = (-distance - radiusVector).x;
    } else {
        capsulePoint = nearestOnSegment;
        meshPoint = nearestOnEdge;
        normal = directionOrFallback(capsulePoint - meshPoint, triangle.normal);

        const V4 gap = meshPoint - capsulePoint;
        const V4 separationVector = sqrt4(dot4(gap, gap)) - radiusVector;

        if (!allLessEqualXyzw(separationVector, V4::splat(0.0f))) return 0;

        separation = separationVector.x;
    }

    writeContact(contacts[0], normal, separation, meshPoint, capsulePoint - radiusVector * normal, mesh, key);

    return 1;
}

// 0x8B9630: both ends on one side of the plane
u32 sameSide(const CapsuleSegment& segment, f32 halfLength, f32 radius, const V4 endDistances[2],
             const Triangle& triangle, const Frame& mesh, Contact* contacts, u32 maxContacts, u32 key) {
    const V4 segmentEnds[2] = {segment.p0, segment.p1};
    const V4 negativeTolerance = -V4::splat(kInsideTolerance);
    bool endInside[2];
    u32 insideCount = 0;
    u32 outsideCount = 0;

    for (int i = 0; i < 2; i++) {
        bool inside = true;

        for (int k = 0; k < 3 && inside; k++) {
            const V4 edgeSideNormal = cross4(triangle.normal, triangle.edges[k]);
            const V4 sideDistance = dot4(segmentEnds[i] - triangle.points[k], edgeSideNormal);
            inside = allLessEqualXyzw(negativeTolerance, sideDistance);
        }

        endInside[i] = inside;

        if (inside) {
            insideCount++;
        } else {
            outsideCount++;
        }
    }

    u32 contactCount = 0;
    const V4 radiusVector = V4::splat(radius);

    if (insideCount != 0) {
        // The capsule's reach below an inside end along the side's normal n': the radius when the
        // other end is farther from the plane, else from the axis' slope (cos limit L/√(L² + r²))
        const V4 halfLengthVector = V4::splat(halfLength);
        const V4 segmentLength = halfLengthVector + halfLengthVector;
        const V4 segmentLengthSquared = segmentLength * segmentLength;
        const V4 cosineLimit = segmentLength / sqrt4(segmentLengthSquared + radiusVector * radiusVector);
        const V4 distanceSum = endDistances[1] + endDistances[0];
        const V4 facingNormal = selectLess(distanceSum, V4::splat(0.0f), -triangle.normal, triangle.normal);

        for (int i = 0; i < 2; i++) {
            if (maxContacts <= contactCount) return contactCount;
            if (!endInside[i]) continue;

            const V4 endPoint = segmentEnds[i];
            const V4 heightAbovePlane = dot4(endPoint - triangle.points[0], triangle.normal);
            const V4 projection = endPoint - heightAbovePlane * triangle.normal;
            const V4 axis = segmentEnds[1 - i] - endPoint;
            const V4 unitAxis = (V4::splat(1.0f) / sqrt4(dot4(axis, axis))) * axis;
            const V4 cosineTheta = -dot4(unitAxis, facingNormal);
            const V4 lengthCosine = segmentLength * cosineTheta;
            V4 reach;

            if (allLessEqualXyzw(cosineTheta, V4::splat(0.0f))) {
                reach = radiusVector;
            } else if (allLessEqualXyzw(cosineTheta, cosineLimit)) {
                reach = radiusVector / sqrt4(V4::splat(1.0f) - cosineTheta * cosineTheta);
            } else {
                reach = sqrt4((radiusVector * radiusVector - segmentLengthSquared) + lengthCosine * lengthCosine) +
                        lengthCosine;
            }

            const V4 gap = projection - endPoint;
            const V4 separationVector = sqrt4(dot4(gap, gap)) - radiusVector;

            if (!allLessEqualXyzw(separationVector, V4::splat(0.0f))) continue;

            writeContact(contacts[contactCount], facingNormal, separationVector.x, projection,
                         endPoint - reach * facingNormal, mesh, key);
            contactCount++;
        }
    }

    if (outsideCount == 0 || maxContacts <= contactCount) return contactCount;

    // The nearest edge (one end outside) or the two nearest (both)
    SegmentEdge edgeClosest[3];

    for (int k = 0; k < 3; k++) {
        edgeClosest[k] = closestSegmentEdge(segment.p0, segment.d, triangle.points[k], triangle.edges[k]);
    }

    const f32 squaredDistance0 = edgeClosest[0].squaredDistance;
    const f32 squaredDistance1 = edgeClosest[1].squaredDistance;
    const f32 squaredDistance2 = edgeClosest[2].squaredDistance;
    int pickedEdge[2] = {0, 0};

    if (outsideCount == 1) {
        if (squaredDistance0 < squaredDistance1) {
            pickedEdge[0] = squaredDistance0 < squaredDistance2 ? 0 : 2;
        } else {
            pickedEdge[0] = squaredDistance1 < squaredDistance2 ? 1 : 2;
        }
    } else if (squaredDistance0 < squaredDistance1) {
        pickedEdge[0] = 0;
        pickedEdge[1] = squaredDistance2 < squaredDistance1 ? 2 : 1;
    } else {
        pickedEdge[0] = 1;
        pickedEdge[1] = squaredDistance2 < squaredDistance0 ? 2 : 0;
    }

    for (u32 j = 0; j < outsideCount; j++) {
        if (maxContacts <= contactCount) return contactCount;

        const SegmentEdge& closest = edgeClosest[pickedEdge[j]];
        const V4 capsulePoint = closest.onSegment;
        const V4 meshPoint = closest.onEdge;
        const V4 normal = directionOrFallback(capsulePoint - meshPoint, triangle.normal);
        const V4 gap = meshPoint - capsulePoint;
        const V4 separationVector = sqrt4(dot4(gap, gap)) - radiusVector;

        if (!allLessEqualXyzw(separationVector, V4::splat(0.0f))) continue;

        writeContact(contacts[contactCount], normal, separationVector.x, meshPoint,
                     capsulePoint - radiusVector * normal, mesh, key);
        contactCount++;
    }

    return contactCount;
}

}  // namespace

u32 collideTriangleCapsule(const CapsuleSegment& segment, f32 halfLength, f32 radius, V4 vertexA, V4 vertexB,
                           V4 vertexC, const Frame& mesh, Contact* contacts, u32 maxContacts, u32 key) {
    Triangle triangle;
    triangle.points[0] = vertexA;
    triangle.points[1] = vertexB;
    triangle.points[2] = vertexC;
    triangle.edges[0] = vertexB - vertexA;
    triangle.edges[1] = vertexC - vertexB;
    triangle.edges[2] = vertexA - vertexC;

    const V4 rawNormal = cross4(triangle.edges[0], triangle.edges[1]);
    triangle.normal = rawNormal * (V4::splat(1.0f) / sqrt4(dot4(rawNormal, rawNormal)));

    const V4 endDistances[2] = {dot4(triangle.normal, segment.p0 - vertexA),
                                dot4(triangle.normal, segment.p1 - vertexA)};
    const V4 distanceProduct = endDistances[1] * endDistances[0];

    if (allLessEqualXyzw(V4::splat(0.0f), distanceProduct)) {
        return sameSide(segment, halfLength, radius, endDistances, triangle, mesh, contacts, maxContacts, key);
    }

    return crossing(segment, radius, endDistances, triangle, mesh, contacts, key);
}

namespace {

// The triangle's faces' points and edges (0xCB27B0, 0xDB5914), as the box routine's: kTriangleIndices and kTriangleEdges
// above (the hull routine's copy was identical, kept once)

// A direction through a frame's rotation, the scalar sums: (r0·v.x + r1·v.y) + r2·v.z
Vec3 rotateScalar(const Frame& frame, Vec3 vector) {
    return {
        (frame.r0.x * vector.x + frame.r1.x * vector.y) + frame.r2.x * vector.z,
        (frame.r0.y * vector.x + frame.r1.y * vector.y) + frame.r2.y * vector.z,
        (frame.r0.z * vector.x + frame.r1.z * vector.y) + frame.r2.z * vector.z,
    };
}

// A point through a frame, the scalar sums: ((r0·p.x + r1·p.y) + r2·p.z) + T
Vec3 applyScalar(const Frame& frame, Vec3 point) {
    const Vec3 rotated = rotateScalar(frame, point);

    return {rotated.x + frame.t.x, rotated.y + frame.t.y, rotated.z + frame.t.z};
}

// (a.y·b.y + a.x·b.x) + a.z·b.z
f32 dotScalar(Vec3 a, Vec3 b) { return (a.y * b.y + a.x * b.x) + a.z * b.z; }

// 0x9233D0: A's faces against B (FaceQuery as 0x8CC1F0's)
FaceQuery queryFacesScalar(const Frame& frameA, const Polytope& a, const Frame& frameB, const Polytope& b) {
    FaceQuery best;

    for (u32 i = 0; i < a.faceCount; i++) {
        const PolytopeFace& face = a.faces[i];
        const Vec3 worldNormal = rotateScalar(frameA, face.normal);
        const f32 worldOffset = dotScalar(frameA.t.xyz(), worldNormal) + face.offset;
        const Vec3 flippedNormal{-worldNormal.x, -worldNormal.y, -worldNormal.z};

        const Vec3 directionInB{
            (frameB.r0.x * flippedNormal.x + frameB.r0.y * flippedNormal.y) + frameB.r0.z * flippedNormal.z,
            (frameB.r1.x * flippedNormal.x + frameB.r1.y * flippedNormal.y) + frameB.r1.z * flippedNormal.z,
            (frameB.r2.x * flippedNormal.x + frameB.r2.y * flippedNormal.y) + frameB.r2.z * flippedNormal.z,
        };
        f32 highest = -kFloatMax;
        i32 supportIndex = -1;

        for (u32 j = 0; j < b.pointCount; j++) {
            const f32 projection = dotScalar(b.points[j], directionInB);

            if (projection > highest) {  // COMISS, JBE
                highest = projection;
                supportIndex = i32(j);
            }
        }

        // (no support only for a NaN direction: the exe reads the point before B's first, and the
        // separation is NaN whichever it is)
        const Vec3 supportPoint = supportIndex < 0 ? Vec3{} : applyScalar(frameB, b.points[supportIndex]);
        const f32 separation = dotScalar(supportPoint, worldNormal) - worldOffset;

        if (separation > 0.0f) return {separation, i32(i)};
        if (separation > best.separation) best = {separation, i32(i)};
    }

    return best;
}

// 0x922610 (the edge pairs left out: CollideTriangle.h)
SatResult querySatScalar(const Frame& frameA, const Polytope& a, const Frame& frameB, const Polytope& b) {
    const FaceQuery queryA = queryFacesScalar(frameA, a, frameB, b);

    if (0.0f < queryA.separation) return {kTriangleAxisSeparated, queryA.face, -1, queryA.separation};

    const FaceQuery queryB = queryFacesScalar(frameB, b, frameA, a);

    if (!(queryB.separation <= 0.0f)) return {kTriangleAxisSeparated, -1, queryB.face, queryB.separation};

    if (queryB.separation * kFaceBiasScale + kFaceBiasOffset < queryA.separation) {
        return {kTriangleAxisFaceOfA, queryA.face, -1, queryA.separation};
    }

    return {kTriangleAxisFaceOfB, -1, queryB.face, queryB.separation};
}

// 0x922270: A's face `referenceFaceIndex` against B (as 0x894190, scalar)
u32 faceContactsScalar(Contact* contacts, u32 maxContacts, const Frame& frameA, const Polytope& a, const Frame& frameB,
                       const Polytope& b, u32 referenceFaceIndex, bool reduce, bool swapped) {
    const PolytopeFace& referenceFace = a.faces[referenceFaceIndex];
    const Vec3 localNormal = referenceFace.normal;
    const Vec3 worldNormal = rotateScalar(frameA, localNormal);
    const f32 worldOffset = dotScalar(frameA.t.xyz(), worldNormal) + referenceFace.offset;

    // B's face most opposed to it (the first of equals)
    const Vec3 normalInB{dotScalar(frameB.r0.xyz(), worldNormal), dotScalar(frameB.r1.xyz(), worldNormal),
                         dotScalar(frameB.r2.xyz(), worldNormal)};
    u32 incidentFaceIndex = 0;
    f32 leastDot = dotScalar(b.faces[0].normal, normalInB);

    for (u32 i = 1; i < b.faceCount; i++) {
        const f32 faceDot = dotScalar(b.faces[i].normal, normalInB);

        if (leastDot > faceDot) {
            leastDot = faceDot;
            incidentFaceIndex = i;
        }
    }

    // 0x9217F0: the incident face's points in the world, their feature ids
    ClipPoint polygon[kClipMax];
    u32 polygonCount = 0;
    {
        const PolytopeFace& incidentFace = b.faces[incidentFaceIndex];

        for (u32 k = 0; k < incidentFace.count; k++) {
            const Vec3 worldPoint = applyScalar(frameB, b.points[b.indices[incidentFace.first + k]]);
            const u32 pointBits = k & kFeaturePointMask;
            const u32 kindBits = ((swapped ? kFeatureKindSwappedBit : 0u) + kFeatureKindIncident) << kFeatureKindShift;
            const u32 pointAndKind = pointBits | kindBits;
            const u32 withIncident = (pointAndKind << kFeatureFaceShift) | (incidentFaceIndex & kFeatureFaceMask);
            const u32 featureId = (withIncident << kFeatureFaceShift) | (referenceFaceIndex & kFeatureFaceMask);

            polygon[polygonCount++] = {worldPoint.x, worldPoint.y, worldPoint.z, featureId};
        }
    }

    // 0x9215A0: the side planes of A's face
    ClipPlane planes[kClipMax];
    u32 planeCount = 0;
    {
        Vec3 previousPoint = a.points[a.indices[referenceFace.first + referenceFace.count - 1]];

        for (u32 k = 0; k < referenceFace.count; k++) {
            const Vec3 currentPoint = a.points[a.indices[referenceFace.first + k]];
            const Vec3 edgeVector{currentPoint.x - previousPoint.x, currentPoint.y - previousPoint.y,
                                  currentPoint.z - previousPoint.z};

            Vec3 sideNormal{
                edgeVector.y * localNormal.z - edgeVector.z * localNormal.y,
                edgeVector.z * localNormal.x - edgeVector.x * localNormal.z,
                edgeVector.x * localNormal.y - edgeVector.y * localNormal.x,
            };
            const f32 inverseLength = 1.0f / std::sqrt((sideNormal.y * sideNormal.y + sideNormal.x * sideNormal.x) +
                                                       sideNormal.z * sideNormal.z);

            sideNormal = {sideNormal.x * inverseLength, sideNormal.y * inverseLength, sideNormal.z * inverseLength};

            const Vec3 worldSideNormal = rotateScalar(frameA, sideNormal);
            planes[planeCount++] = {
                worldSideNormal,
                ((frameA.t.x * worldSideNormal.x + frameA.t.y * worldSideNormal.y) + frameA.t.z * worldSideNormal.z) +
                    dotScalar(sideNormal, previousPoint),
            };
            previousPoint = currentPoint;
        }
    }

    polygonCount = clipPolygon(polygon, polygonCount, planes, planeCount);

    f32 separations[kClipMax];
    const u32 keptCount = filterClipped(separations, polygon, polygonCount, {worldNormal, worldOffset}, reduce);
    u32 contactCount = 0;

    for (u32 i = 0; i < keptCount; i++) {
        if (maxContacts <= contactCount) return contactCount;

        const ClipPoint& point = polygon[i];
        const f32 separation = separations[i];
        const Vec3 pointOnA{point.x - worldNormal.x * separation, point.y - worldNormal.y * separation,
                            point.z - worldNormal.z * separation};
        Contact& contact = contacts[contactCount++];

        if (!swapped) {
            contact.normal = worldNormal;
            contact.pointA = pointOnA;
            contact.pointB = {point.x, point.y, point.z};
        } else {
            contact.normal = {-worldNormal.x, -worldNormal.y, -worldNormal.z};
            contact.pointA = {point.x, point.y, point.z};
            contact.pointB = pointOnA;
        }

        contact.separation = separation;
        contact.featureId = 0;
        contact.key = kHullTriangleContactKey;
    }

    return contactCount;
}

}  // namespace

u32 collideTriangleHull(const Polytope& hull, const Frame& hullFrame, Vec3 vertexA, Vec3 vertexB, Vec3 vertexC,
                        Contact* contacts, u32 maxContacts, bool reduce, bool /*edges*/) {
    // 0x922790: the triangle's normal (b − a) × (c − a) normalised, its two faces
    Vec3 normal{
        (vertexC.z - vertexA.z) * (vertexB.y - vertexA.y) - (vertexC.y - vertexA.y) * (vertexB.z - vertexA.z),
        (vertexC.x - vertexA.x) * (vertexB.z - vertexA.z) - (vertexC.z - vertexA.z) * (vertexB.x - vertexA.x),
        (vertexC.y - vertexA.y) * (vertexB.x - vertexA.x) - (vertexC.x - vertexA.x) * (vertexB.y - vertexA.y),
    };
    const f32 inverseLength = 1.0f / std::sqrt((normal.y * normal.y + normal.x * normal.x) + normal.z * normal.z);

    normal = {normal.x * inverseLength, normal.y * inverseLength, normal.z * inverseLength};

    const Vec3 flippedNormal{-normal.x, -normal.y, -normal.z};
    const Vec3 trianglePoints[3] = {vertexA, vertexB, vertexC};
    const PolytopeFace triangleFaces[2] = {
        {normal, (vertexA.y * normal.y + vertexA.x * normal.x) + vertexA.z * normal.z, 3, 0},
        {flippedNormal, (flippedNormal.y * vertexA.y + flippedNormal.x * vertexA.x) + flippedNormal.z * vertexA.z, 3,
         3},
    };
    const Polytope trianglePolytope{trianglePoints, triangleFaces, kTriangleEdges, kTriangleIndices, 3, 2, 3};

    const Frame identity;
    const SatResult axis = querySatScalar(hullFrame, hull, identity, trianglePolytope);

    // 0x921940
    switch (axis.type) {
        case kTriangleAxisFaceOfA:
            return faceContactsScalar(contacts, maxContacts, hullFrame, hull, identity, trianglePolytope, u32(axis.a),
                                      reduce, false);
        case kTriangleAxisFaceOfB:
            return faceContactsScalar(contacts, maxContacts, identity, trianglePolytope, hullFrame, hull, u32(axis.b),
                                      reduce, true);
        default:
            return 0;
    }
}

u32 collideTriangleSphere(V4 centre, f32 radius, V4 vertexA, V4 vertexB, V4 vertexC, const Frame& mesh, u32 key,
                          Contact& contact) {
    const V4 nearestPoint = closestPointOnTriangle(centre, vertexA, vertexB, vertexC);
    const V4 towardCentre = centre - nearestPoint;
    const V4 squaredDistance = dot4(towardCentre, towardCentre);
    const f32 radiusSquared = radius * radius;

    if (radiusSquared < squaredDistance.x && radiusSquared < squaredDistance.y && radiusSquared < squaredDistance.z) {
        return 0;
    }

    // The direction from the triangle to the centre, or the face's normal when the centre is on it
    const V4 faceNormal = cross4(vertexB - vertexC, vertexC - vertexA);
    V4 normal = selectLess(-squaredDistance, V4::splat(0.0f), towardCentre, faceNormal);
    normal = (V4::splat(1.0f) / sqrt4(dot4(normal, normal))) * normal;

    const V4 deepestPoint = centre - normal * V4::splat(radius);  // the sphere's deepest point
    const V4 gap = deepestPoint - nearestPoint;
    const f32 depth = sqrt4(dot4(gap, gap)).x;

    contact.normal = mulRows(mesh.rotation(), normal).xyz();
    contact.separation = -depth;
    contact.pointA = mesh.apply(nearestPoint).xyz();
    contact.featureId = 0;
    contact.pointB = mesh.apply(deepestPoint).xyz();
    contact.key = key;

    return 1;
}

V4 closestPointOnTriangle(V4 point, V4 vertexA, V4 vertexB, V4 vertexC) {
    const V4 edgeAB = vertexB - vertexA;
    const V4 edgeAC = vertexC - vertexA;
    const V4 edgeBC = vertexC - vertexB;

    // The vertices relative to the point
    const V4 relativeA = vertexA - point;
    const V4 relativeB = vertexB - point;
    const V4 relativeC = vertexC - point;

    const f32 alongABFromA = -dot3(relativeA, edgeAB);  // (p − a)·ab
    const f32 alongABFromB = dot3(relativeB, edgeAB);   // (b − p)·ab
    const f32 alongACFromA = -dot3(relativeA, edgeAC);  // (p − a)·ac
    const f32 alongACFromC = dot3(relativeC, edgeAC);   // (c − p)·ac

    if (alongABFromA <= 0.0f && alongACFromA <= 0.0f) return vertexA;

    const f32 alongBCFromB = -dot3(relativeB, edgeBC);  // (p − b)·bc
    const f32 alongBCFromC = dot3(relativeC, edgeBC);   // (c − p)·bc

    if (alongABFromB <= 0.0f && alongBCFromB <= 0.0f) return vertexB;
    if (alongACFromC <= 0.0f && alongBCFromC <= 0.0f) return vertexC;

    const V4 faceCross = cross4(edgeAB, edgeAC);
    const f32 sideAB = dot3(cross4(relativeA, relativeB), faceCross);

    if (sideAB <= 0.0f && 0.0f <= alongABFromA && 0.0f <= alongABFromB) {
        return vertexA + (edgeAB * V4::splat(alongABFromA)) / V4::splat(alongABFromB + alongABFromA);
    }

    const f32 sideBC = dot3(cross4(relativeB, relativeC), faceCross);

    if (sideBC <= 0.0f && 0.0f <= alongBCFromB && 0.0f <= alongBCFromC) {
        return vertexB + (edgeBC * V4::splat(alongBCFromB)) / V4::splat(alongBCFromC + alongBCFromB);
    }

    const f32 sideCA = dot3(cross4(relativeC, relativeA), faceCross);

    if (sideCA <= 0.0f && 0.0f <= alongACFromA && 0.0f <= alongACFromC) {
        return vertexA + (edgeAC * V4::splat(alongACFromA)) / V4::splat(alongACFromC + alongACFromA);
    }

    // The face: a, b and c weighed by sideBC, sideCA and the rest of 1
    const V4 inverseSum = (V4::splat(1.0f) / V4::splat((sideBC + sideCA) + sideAB)).masked();
    const V4 weightA = V4::splat(sideBC) * inverseSum;
    const V4 weightB = inverseSum * V4::splat(sideCA);
    const V4 weightC = (V4::splat(1.0f) - weightA) - weightB;

    return (vertexA * weightA + vertexB * weightB) + vertexC * weightC;
}

}  // namespace LyN::MotionLibrary
