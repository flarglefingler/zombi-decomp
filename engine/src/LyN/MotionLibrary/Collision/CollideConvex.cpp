#include "MotionLibrary/Collision/CollideConvex.h"

#include <bit>
#include <cmath>
#include <vector>

#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Collision/Gjk.h"
#include "MotionLibrary/Collision/PolytopeContacts.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Collision/Polytope.h"

// CollideConvex (source): the narrowphase routines of the convex pairs that no other file takes: capsule against
// capsule (the clip of nearly parallel axes, else the closest points of the two segments), capsule against hull
// (GJK distance, the segment clipped by the nearest face's side planes, else the polytope routines) and hull
// against hull (the separating axis, then the polytope contacts), plus the hull face's side planes they share.
// Was: collide_capsule_capsule.cpp, collide_capsule_hull.cpp, collide_hull_hull.cpp.
// Specified in docs/formats/motion_library.md 8.4.

namespace LyN::MotionLibrary {

namespace {

constexpr f32 kTolerance = 1e-05f;  // 0xC6C3B0, 0xCB28A0

// 0xCB37F0 (bits 0x3F7F3B64): the cosine above which two axes (or a normal and a face) are parallel
constexpr f32 kParallelCosine = 0.997f;

constexpr u32 kStartTag = 0x80000000u;   // the feature id of A's first end (esi)
constexpr u32 kEndTag = 0x81000000u;     // ... of its second end ([ebp−0x78])
constexpr u32 kConvexKey = 0xFFFF0000u;  // the key a convex pair's contacts carry (+0x2C of the contact)

// The face index goes into the low 12 bits of the clipped segment's feature id (0x92E7D0)
constexpr u32 kFaceIndexMask = 0xFFF;

// The GJK iteration limit of the capsule's core segment against the hull (0x8A1220's argument at 0x92E840)
constexpr i32 kHullSegmentGjkIterations = 0x10;

const V4 kOne = V4::splat(1.0f);  // 0xD25210

// A point of A's clipped segment and its feature id
struct Tagged {
    V4 point;
    u32 tag = 0;
};

// 0x92E520 / 0x92E6F0 (this, B's frame, A's frame): A's frame in B's. The rotation's rows are A's
// axes in B's (each (y + x) + z of the axes' products), the translation A's origin in B's frame
// plus B's origin negated in it: the dot products of B's rows with each, summed (x + y) + z
// (which rounds as (y + x) + z does)
Frame relativeFrame(const Frame& b, const Frame& a) {
    auto row = [&](V4 axis) { return V4{dot3(axis, b.r0), dot3(axis, b.r1), dot3(axis, b.r2), 0}; };
    const V4 originOfA{dot3(b.r0, a.t), dot3(b.r1, a.t), dot3(b.r2, a.t), 0};
    const V4 negatedOriginOfB = -b.t;
    const V4 originOfB{dot3(b.r0, negatedOriginOfB), dot3(b.r1, negatedOriginOfB), dot3(b.r2, negatedOriginOfB), 0};

    return {row(a.r0), row(a.r1), row(a.r2), originOfA + originOfB};
}

// The point on B's segment (q0 + t·d2, t clamped to the segment: its end q0 for a projection that
// isn't above 0, q1 when d2·d2 isn't above it) nearest `point` (0x92D9B0 and 0x92DA54)
V4 nearestOnSegment(V4 point, V4 segmentStart, V4 segmentEnd, V4 segmentDirection) {
    const f32 along = dot3(segmentDirection, point - segmentStart);
    if (along <= 0.0f) return segmentStart;

    const f32 lengthSquared = dot3(segmentDirection, segmentDirection);
    if (lengthSquared <= along) return segmentEnd;

    return V4::splat(along / lengthSquared) * segmentDirection + segmentStart;
}

}  // namespace

// This function stays whole (about 170 lines): the two branches share the lambda and the locals, and a cut changes
// what the compiler inlines in this unit.
u32 collideCapsuleCapsule(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& capsuleA = static_cast<const ShapeCapsule&>(*pair.shapeA);
    const auto& capsuleB = static_cast<const ShapeCapsule&>(*pair.shapeB);

    // 0x92E3A0
    const Frame frameA = masked(pair.frameA);
    const Frame frameB = masked(pair.frameB);
    const f32 halfLengthA = capsuleA.halfLength;
    const f32 radiusA = capsuleA.radius;
    const f32 halfLengthB = capsuleB.halfLength;
    const f32 radiusB = capsuleB.radius;
    const V4 zero{};
    const V4 one = V4::splat(1.0f);                      // 0xD25210
    const f32 radiusSum = radiusB + radiusA;             // the radii's sum, B's first
    const f32 coincident = radiusSum * kTolerance * 0.5f;  // [ebp−0x190]

    // A's segment in B's frame: its start P and its direction D; B's segment Q0 to Q0 + d2
    const Frame relative = relativeFrame(frameB, frameA);
    const V4 startA = relative.apply(V4{0, -halfLengthA, 0, 0});                       // P
    const V4 directionA = mulRows(relative.rotation(), V4{0, halfLengthA * 2.0f, 0, 0});  // D
    const V4 startB = V4{0, -halfLengthB, 0, 0};                                       // Q0
    const V4 directionB = V4{0, halfLengthB * 2.0f, 0, 0};                             // d2
    const V4 cosine = dot4(directionB, directionA) / (V4::splat(halfLengthB * 2.0f) * V4::splat(halfLengthA * 2.0f));

    // The contacts are written in B's frame, then turned to the world through it
    auto writeContact = [&](Contact& contact, V4 normal, f32 separation, V4 pointA, u32 featureId, V4 pointB) {
        contact.normal = mulRows(frameB.rotation(), normal).xyz();
        contact.separation = separation;
        contact.pointA = frameB.apply(pointA).xyz();
        contact.featureId = featureId;
        contact.pointB = frameB.apply(pointB).xyz();
        contact.key = kConvexKey;
    };

    if (kParallelCosine < std::fabs(cosine.x)) {
        // Nearly parallel: A's segment clipped to B's slab, first by Y ≥ −hB (the plane −u)
        const V4 axisB = directionB / V4::splat(halfLengthB * 2.0f);  // u
        const V4 negatedAxisB = -axisB;
        const f32 startPlaneOffset = dot3(negatedAxisB, startB);
        const V4 endB = directionB + startB;  // Q1
        const f32 endPlaneOffset = dot3(endB, axisB);
        const V4 endA = directionA + startA;  // E
        const f32 startDistance = dot3(negatedAxisB, startA) - startPlaneOffset;
        const f32 endDistance = dot3(negatedAxisB, endA) - startPlaneOffset;
        Tagged afterStartPlane[2];
        u32 count = 0;

        if (startDistance <= 0.0f) afterStartPlane[count++] = {startA, kStartTag};
        if (endDistance <= 0.0f) afterStartPlane[count++] = {endA, kEndTag};
        if (endDistance * startDistance < 0.0f) {
            const f32 t = startDistance / (startDistance - endDistance);
            const V4 crossing = V4::splat(t) * (endA - startA) + startA;
            afterStartPlane[count++] = {crossing, 0.0f < startDistance ? kStartTag : kEndTag};
        }

        if (count == 2) {
            // ... then by Y ≤ hB (the plane u)
            const V4 point0 = afterStartPlane[0].point;
            const V4 point1 = afterStartPlane[1].point;
            const f32 distance0 = dot3(axisB, point0) - endPlaneOffset;
            const f32 distance1 = dot3(axisB, point1) - endPlaneOffset;
            Tagged afterEndPlane[2];
            u32 kept = 0;

            if (distance0 <= 0.0f) afterEndPlane[kept++] = afterStartPlane[0];
            if (distance1 <= 0.0f) afterEndPlane[kept++] = afterStartPlane[1];
            if (distance1 * distance0 < 0.0f) {
                const f32 t = distance0 / (distance0 - distance1);
                const V4 crossing = V4::splat(t) * (point1 - point0) + point0;
                afterEndPlane[kept++] = {crossing, 0.0f < distance0 ? afterStartPlane[0].tag : afterStartPlane[1].tag};
            }

            if (kept == 2) {
                // Each point against its nearest point on B's segment: a contact within the sum
                const V4 clipped0 = afterEndPlane[0].point;
                const V4 clipped1 = afterEndPlane[1].point;
                const V4 nearest0 = nearestOnSegment(clipped0, startB, endB, directionB);
                const V4 toNearest0 = nearest0 - clipped0;
                const V4 lengthSquared0 = dot4(toNearest0, toNearest0);
                const V4 nearest1 = nearestOnSegment(clipped1, startB, endB, directionB);
                const V4 toNearest1 = nearest1 - clipped1;
                const V4 lengthSquared1 = dot4(toNearest1, toNearest1);
                const f32 length0 = std::sqrt(lengthSquared0.x);
                const f32 length1 = std::sqrt(lengthSquared1.x);

                // The normals: each direction over its length, a tiny one taking the other's, both
                // tiny a unit vector perpendicular to D (0x90FC20)
                V4 normal0;
                V4 normal1;
                if (kTolerance < length0) {
                    normal0 = toNearest0 / V4::splat(length0);
                    normal1 = kTolerance < length1 ? toNearest1 / V4::splat(length1) : normal0;
                } else if (kTolerance < length1) {
                    normal1 = toNearest1 / V4::splat(length1);
                    normal0 = normal1;
                } else {
                    V4 perpendicularToA = perpendicular(directionA);
                    normal0 = normal1 = (one / sqrt4(dot4(perpendicularToA, perpendicularToA))) * perpendicularToA;
                }

                u32 contactCount = 0;
                if (length0 <= radiusSum) {
                    writeContact(out[contactCount++], normal0, length0 - radiusSum,
                                 normal0 * V4::splat(radiusA) + clipped0, afterEndPlane[0].tag,
                                 nearest0 - normal0 * V4::splat(radiusB));
                }

                if (length1 <= radiusSum) {
                    writeContact(out[contactCount++], normal1, length1 - radiusSum,
                                 normal1 * V4::splat(radiusA) + clipped1, afterEndPlane[1].tag,
                                 nearest1 - normal1 * V4::splat(radiusB));
                }

                return contactCount;
            }
        }
    }

    // The segments' closest points (Eberly's, the overlap test's 0x92E0A0): A's P + s·D against
    // B's Q0 + t·d2 (the letters of the formula: a = D·D, b = d2·D, e = d2·d2, c = r·D, f = r·d2)
    const V4 startOffset = startA - startB;  // r
    const f32 lengthSquaredA = dot3(directionA, directionA);  // a
    const f32 tolerance = lengthSquaredA * kTolerance;
    const f32 directionsDot = dot3(directionB, directionA);  // b
    const f32 lengthSquaredB = dot3(directionB, directionB);  // e
    const f32 offsetDotA = dot3(startOffset, directionA);     // c
    const f32 offsetDotB = dot3(startOffset, directionB);     // f
    const f32 denominator = lengthSquaredB * lengthSquaredA - directionsDot * directionsDot;
    f32 sNumerator;
    f32 sDenominator;
    f32 tNumerator;
    f32 tDenominator;

    if (std::fabs(denominator) <= tolerance) {
        // Parallel: s from 0, t from f / e
        sNumerator = 0.0f;
        sDenominator = lengthSquaredB;
        tNumerator = offsetDotB;
        tDenominator = lengthSquaredB;
    } else {
        sNumerator = offsetDotB * directionsDot - offsetDotA * lengthSquaredB;
        tNumerator = lengthSquaredA * offsetDotB - offsetDotA * directionsDot;
        sDenominator = denominator;
        tDenominator = denominator;
        if (sNumerator < 0.0f) {
            sNumerator = 0.0f;
            tNumerator = offsetDotB;
            tDenominator = lengthSquaredB;
        } else if (denominator < sNumerator) {
            sNumerator = denominator;
            tNumerator = offsetDotB + directionsDot;
            tDenominator = lengthSquaredB;
        }
    }

    f32 closestS;
    f32 closestT;

    // [the end of B's segment reached: s from the projection of that end on A's, clamped]
    auto clampedS = [&](f32 numerator) {
        if (numerator < 0.0f) return 0.0f;
        if (lengthSquaredA < numerator) return 1.0f;

        return numerator / lengthSquaredA;
    };

    if (tNumerator < 0.0f) {
        closestT = 0.0f;
        closestS = clampedS(-offsetDotA);
    } else if (tDenominator < tNumerator) {
        closestT = 1.0f;
        closestS = clampedS(directionsDot + (-offsetDotA));
    } else {
        closestS = sNumerator / sDenominator;
        closestT = tNumerator / tDenominator;
    }

    const V4 nearestOnA = startA + directionA * V4::splat(closestS);
    const V4 nearestOnB = startB + directionB * V4::splat(closestT);
    const V4 separationVector = (startOffset + directionA * V4::splat(closestS)) - directionB * V4::splat(closestT);
    const V4 distanceSquared = dot4(separationVector, separationVector);

    if (!(distanceSquared.x <= radiusSum * radiusSum)) return 0;

    const f32 length = std::sqrt(distanceSquared.x);
    V4 normal = nearestOnB - nearestOnA;
    if (std::fabs(length - 0.0f) <= coincident) {
        // The segments meet: the axes' cross product, a vector perpendicular to A's when that is
        // tiny as well
        normal = cross4(directionB, directionA);

        const V4 absolute = abs4(normal - zero);
        if (absolute.x <= kTolerance && absolute.y <= kTolerance && absolute.z <= kTolerance &&
            absolute.w <= kTolerance) {
            normal = perpendicular(directionA);
        }
    }

    normal = (one / sqrt4(dot4(normal, normal))) * normal;  // 0x8DF5B0
    writeContact(out[0], normal, length - radiusSum, normal * V4::splat(radiusA) + nearestOnA, 0,
                 nearestOnB - normal * V4::splat(radiusB));

    return 1;
}

namespace {

// 0x92F060: the polytope's face whose normal in the world is the most along `direction` (the first of
// equals; −1 with no face)
i32 faceAlong(const Frame& frame, const Polytope& polytope, V4 direction) {
    f32 bestScore = -3.4028235e38f;  // 0xCB28F0: the lowest float, any face beats it
    i32 face = -1;
    for (u32 i = 0; i < polytope.faceCount; i++) {
        const V4 normal = mulRows(frame.rotation(), V4::from(polytope.faces[i].normal));
        const f32 score = dot3(normal, direction);
        if (bestScore < score) {
            bestScore = score;
            face = i32(i);
        }
    }

    return face;
}

}  // namespace

// 0x8936C0: the hull's face's side planes in the world, from its edges in the edge list's order:
// an edge whose first face is the face runs from its first point to its second, one whose second
// face is runs back; the plane's normal the edge × the face's normal, normalised, its offset taken
// at the edge's first point. (0x8934F0, the box's, walks the face's points instead.)
std::vector<ClipPlane> hullFaceSidePlanes(const ShapeConvex& hull, u32 face, const Frame& frame) {
    const Polytope& polytope = hull.polytope();
    const V4 faceNormal = V4::from(polytope.faces[face].normal);
    std::vector<ClipPlane> planes;

    for (u32 i = 0; i < polytope.edgeCount; i++) {
        const PolytopeEdge& edge = polytope.edges[i];
        const V4 firstPoint = V4::from(hull.points[edge.v0]);
        V4 edgeDirection;

        if (edge.f0 == face) {
            edgeDirection = V4::from(hull.points[edge.v1]) - firstPoint;
        } else if (edge.f1 == face) {
            edgeDirection = firstPoint - V4::from(hull.points[edge.v1]);
        } else {
            continue;
        }

        const V4 crossProduct = cross4(edgeDirection, faceNormal);
        const V4 planeNormal = (kOne / sqrt4(dot4(crossProduct, crossProduct))) * crossProduct;
        const f32 localOffset = dot3(planeNormal, firstPoint);
        const V4 worldNormal = mulRows(frame.rotation(), planeNormal.masked());

        planes.push_back({worldNormal.xyz(), dot3(frame.t, worldNormal) + localOffset});
    }

    return planes;
}

u32 collideCapsuleHull(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& capsule = static_cast<const ShapeCapsule&>(*pair.shapeA);
    const auto& hull = static_cast<const ShapeConvex&>(*pair.shapeB);

    // 0x92F1A0
    const Frame capsuleFrame = masked(pair.frameA);
    const Frame hullFrame = masked(pair.frameB);
    const V4 radius = V4::splat(capsule.radius);
    const V4 halfLength = V4::splat(capsule.halfLength);

    // 0x92E840: the capsule's core segment ((0, −1, 0) and (0, 1, 0) times the half length, 0xCB2270
    // and 0xD25160), the GJK distance to the hull; none beyond the radius
    const V4 coreSegment[2] = {capsuleFrame.apply(V4{0.0f, -1.0f, 0.0f, 0.0f} * halfLength),
                               capsuleFrame.apply(V4{0.0f, 1.0f, 0.0f, 0.0f} * halfLength)};
    const GjkResult gjk = gjkHullSegment(hullFrame, hull, coreSegment, kHullSegmentGjkIterations);

    if (radius.x < gjk.distance.x) return 0;

    const Polytope& polytope = hull.polytope();

    // The distance under which the segment touches the hull is 0xCB37A0, FLT_EPSILON (bits 0x34000000). It stays an
    // inline bit_cast: as a named constexpr the compiler laid the branches out otherwise.
    if (!(std::bit_cast<f32>(0x34000000u) < gjk.distance.x)) {  // 0xCB37A0: FLT_EPSILON
        // 0x92EFE1: touching or crossing: the hull's polytope against the segment
        const SegmentAxis axis = segmentAxis(hullFrame, polytope, coreSegment[0], coreSegment[1]);
        if (axis.type == 0)
            return segmentFaceContacts(out, hullFrame, polytope, coreSegment, radius, u32(axis.a), true);
        if (axis.type == 2) return segmentEdgeContact(out, hullFrame, polytope, coreSegment, radius, u32(axis.a), true);

        return 0;
    }

    // 0x92E9CA: apart: the normal from the segment's point to the hull's, the hull's face facing it
    const V4 closestOffset = gjk.onA - gjk.onB;
    const V4 normal = (kOne / sqrt4(dot4(closestOffset, closestOffset))) * closestOffset;
    const u32 face = u32(faceAlong(hullFrame, polytope, -normal));
    const PolytopeFace& faceData = polytope.faces[face];
    const V4 faceNormal = mulRows(hullFrame.rotation(), V4::from(faceData.normal));
    const f32 faceOffset = dot3(faceNormal, hullFrame.t) + faceData.offset;

    if (kParallelCosine < std::fabs(dot3(faceNormal, normal))) {  // 0xCB37F0: 0.997
        // 0x92EB1F: the segment clipped by the face's side planes (0x8936C0); two points left, a
        // contact for each within the radius of the face's plane (tagged as the clip's), and none
        // otherwise, without the closest points'
        const std::vector<ClipPlane> planes = hullFaceSidePlanes(hull, face, hullFrame);
        SegmentPoint points[2] = {{coreSegment[0].masked(), kStartTag | (face & kFaceIndexMask)},
                                  {coreSegment[1].masked(), kEndTag | (face & kFaceIndexMask)}};  // 0x92E7D0

        if (clipSegmentByPlanes(points, planes.data(), u32(planes.size())) == 2) {  // 0x92EE26
            const V4 contactNormal = -faceNormal;
            u32 made = 0;
            for (const SegmentPoint& clipped : points) {
                const f32 faceDistance = dot3(clipped.p, faceNormal) - faceOffset;
                if (!(faceDistance <= radius.x)) continue;

                Contact& contact = out[made++];
                contact.normal = contactNormal.xyz();
                contact.separation = faceDistance - radius.x;
                contact.pointA = (contactNormal * radius + clipped.p).xyz();
                contact.featureId = clipped.feature;
                contact.pointB = (contactNormal * V4::splat(faceDistance) + clipped.p).xyz();
                contact.key = kConvexKey;
            }

            return made;
        }
    }

    // 0x92ED8C: one contact from the closest points
    Contact& contact = out[0];
    contact.normal = normal.xyz();
    contact.separation = (gjk.distance - radius).x;
    contact.pointA = (normal * radius + gjk.onB).xyz();
    contact.featureId = 0;
    contact.pointB = gjk.onA.xyz();
    contact.key = kConvexKey;

    return 1;
}

u32 collideHullHull(const CollisionPair& pair, Contact* out, u32 max) {
    // 0x92F250
    const Polytope& polytopeA = static_cast<const ShapeConvex&>(*pair.shapeA).polytope();
    const Polytope& polytopeB = static_cast<const ShapeConvex&>(*pair.shapeB).polytope();
    const Frame frameA = masked(pair.frameA);
    const Frame frameB = masked(pair.frameB);
    const SatResult separatingAxis = querySat(frameA, polytopeA, frameB, polytopeB, pair.edgeAxes);

    return polytopeContacts(out, max, frameA, polytopeA, frameB, polytopeB, separatingAxis, pair.patchFilter);
}

}  // namespace LyN::MotionLibrary
