#include "MotionLibrary/Collision/Polytope.h"

#include <cmath>
#include <bit>

#include "MotionLibrary/Collision/contact_reduction.h"

// Polytope (source): the separating-axis test of two convex polytopes (queryFaces, queryEdges, querySat), the face
// clipping of the contact routines (clipByPlane, clipPolygon, filterClipped) and the box polytope's tables and
// constructor. Every function keeps the exe's order of float operations (this module is built without fused
// multiply-add), so the expressions are not factored.
// Was: polytope_sat.cpp (the SAT queries), polygon_clip.cpp (the clip functions), box_polytope.cpp (BoxPolytope).
// Specified by docs/formats/motion_library.md 8.4.

namespace LyN::MotionLibrary {

namespace {

// The separating-axis test (0x8B86B0)
// The face bias of querySat: an edge pair or the other polytope's face wins over a face only by this margin
constexpr f32 kFaceBiasScale = 0.98f;   // 0xC9D2B8
constexpr f32 kFaceBiasOffset = 0.01f;  // 0xD25080

// SatResult::type values
constexpr i32 kSatFaceOfA = 0;    // A's face is the axis
constexpr i32 kSatFaceOfB = 1;    // B's face is the axis
constexpr i32 kSatEdgePair = 2;   // an edge of A and an edge of B
constexpr i32 kSatSeparated = 3;  // a separating axis was found (A's face, or B's)

// queryEdges (0x8CBC80)
constexpr f32 kArcTestEpsilon = 1e-6f;  // the arcs' three products must clear this in magnitude
constexpr f32 kMinAxisLength = 0.001f;  // the edges' cross product shorter than this gives no axis

// clipByPlane (0x90F9D0)
constexpr f32 kClipPlaneEpsilon = 1e-5f;  // a distance within this of the plane counts as 0
constexpr int kSignBitShift = 31;         // the shift that spreads a float's sign bit over an integer

// filterClipped (0x9102F0, 0x90FED0)
constexpr f32 kPointMergeDistance = std::bit_cast<f32>(0x38D1B717u);  // 1e−4 (0x38D1B717)
constexpr u32 kReducedPointCount = 4;                                 // the points kept when `reduce` is set

// BoxPolytope (0xCB27BC, 0xDB5930)
constexpr u16 kBoxFacePointCount = 4;  // the points of each of the box's faces

// A direction through a frame's rotation: (r0·v.x + r1·v.y) + r2·v.z per component (mulRows)
Vec3 rotate3(const Frame& frame, Vec3 direction) { return mulRows(frame.rotation(), V4::from(direction)).xyz(); }

// A point through a frame: ((r0·p.x + T) + r1·p.y) + r2·p.z per component (Frame::apply)
Vec3 apply3(const Frame& frame, Vec3 point) { return frame.apply(V4::from(point)).xyz(); }

// (a.y·b.y + a.x·b.x) + a.z·b.z
f32 dotYXZ3(Vec3 a, Vec3 b) { return (a.y * b.y + a.x * b.x) + a.z * b.z; }

}  // namespace

FaceQuery queryFaces(const Frame& frameA, const Polytope& a, const Frame& frameB, const Polytope& b) {
    // 0x8CC1F0
    FaceQuery best;
    for (u32 i = 0; i < a.faceCount; i++) {
        const PolytopeFace& face = a.faces[i];
        const Vec3 normal = rotate3(frameA, face.normal);
        const f32 planeOffset = ((frameA.t.y * normal.y + frameA.t.x * normal.x) + frameA.t.z * normal.z) + face.offset;
        const Vec3 inverted{-normal.x, -normal.y, -normal.z};

        // The direction in B's frame: each of B's rows dotted with it
        const Vec3 localDirection{(inverted.y * frameB.r0.y + inverted.x * frameB.r0.x) + inverted.z * frameB.r0.z,
                                  (inverted.y * frameB.r1.y + inverted.x * frameB.r1.x) + inverted.z * frameB.r1.z,
                                  (inverted.y * frameB.r2.y + inverted.x * frameB.r2.x) + inverted.z * frameB.r2.z};
        f32 furthest = kPolytopeNoSeparation;
        i32 support = -1;

        for (u32 j = 0; j < b.pointCount; j++) {
            const Vec3 point = b.points[j];
            const f32 along = (point.y * localDirection.y + point.x * localDirection.x) + point.z * localDirection.z;
            if (furthest < along) {
                furthest = along;
                support = i32(j);
            }
        }

        // No point beats −FLT_MAX only when the direction is NaN (a degenerate face's normal): the
        // exe reads the point before B's first (index −1, whatever lies there), and the
        // separation is NaN whichever it is; here the origin stands in
        const Vec3 supportPoint = support < 0 ? Vec3{} : apply3(frameB, b.points[support]);
        const f32 separation = dotYXZ3(supportPoint, normal) - planeOffset;
        if (0.0f < separation) return {separation, i32(i)};
        if (best.separation < separation) best = {separation, i32(i)};
    }

    return best;
}

EdgeQuery queryEdges(const Frame& frameA, const Polytope& a, const Frame& frameB, const Polytope& b) {
    // 0x8CBC80: A in B's frame (0x8DF2E0's inverse of B, then 0x88C560 and A's origin through it)
    const Vec3 negatedOrigin{-frameB.t.x, -frameB.t.y, -frameB.t.z};
    Frame inverseB;
    inverseB.r0 = {frameB.r0.x, frameB.r1.x, frameB.r2.x, 0};
    inverseB.r1 = {frameB.r0.y, frameB.r1.y, frameB.r2.y, 0};
    inverseB.r2 = {frameB.r0.z, frameB.r1.z, frameB.r2.z, 0};
    inverseB.t = {(frameB.r0.y * negatedOrigin.y + frameB.r0.x * negatedOrigin.x) + frameB.r0.z * negatedOrigin.z,
                  (frameB.r1.y * negatedOrigin.y + frameB.r1.x * negatedOrigin.x) + frameB.r1.z * negatedOrigin.z,
                  (frameB.r2.y * negatedOrigin.y + frameB.r2.x * negatedOrigin.x) + frameB.r2.z * negatedOrigin.z, 0};

    Frame aInB;
    const M34 rotation = mulBA(inverseB.rotation(), frameA.rotation());
    aInB.r0 = rotation.r0;
    aInB.r1 = rotation.r1;
    aInB.r2 = rotation.r2;
    const Vec3 origin = apply3(inverseB, frameA.t.xyz());
    aInB.t = V4::from(origin);

    EdgeQuery best;
    f32 most = kPolytopeNoSeparation;
    for (u32 i = 0; i < a.edgeCount; i++) {
        const PolytopeEdge& edgeA = a.edges[i];
        const Vec3 normalA0 = rotate3(aInB, a.faces[edgeA.f0].normal);
        const Vec3 normalA1 = rotate3(aInB, a.faces[edgeA.f1].normal);
        const Vec3 startA = apply3(aInB, a.points[edgeA.v0]);

        for (u32 j = 0; j < b.edgeCount; j++) {
            const PolytopeEdge& edgeB = b.edges[j];
            const Vec3 normalB0 = b.faces[edgeB.f0].normal;
            const Vec3 normalB1 = b.faces[edgeB.f1].normal;
            const Vec3 startB = b.points[edgeB.v0];
            const Vec3 endB = b.points[edgeB.v1];
            const Vec3 vectorB{startB.x - endB.x, startB.y - endB.y, startB.z - endB.z};
            const f32 inverseLengthB =
                1.0f / std::sqrt((vectorB.y * vectorB.y + vectorB.x * vectorB.x) + vectorB.z * vectorB.z);
            const Vec3 directionB{inverseLengthB * vectorB.x, inverseLengthB * vectorB.y, inverseLengthB * vectorB.z};

            // The arcs: A's (−na, −nb) and B's (c, d), the test of 0x8CBC80's three products
            // (na, nb are normalA0, normalA1 here; c, d are normalB0, normalB1)
            const Vec3 arcA0{-normalA0.x, -normalA0.y, -normalA0.z};
            const Vec3 arcA1{-normalA1.x, -normalA1.y, -normalA1.z};
            const Vec3 arcCross{arcA0.z * arcA1.y - arcA0.y * arcA1.z, arcA0.x * arcA1.z - arcA0.z * arcA1.x,
                                arcA0.y * arcA1.x - arcA0.x * arcA1.y};
            const f32 crossAgainstB0 = (arcCross.y * normalB0.y + arcCross.x * normalB0.x) + arcCross.z * normalB0.z;
            const f32 crossAgainstB1 = (arcCross.y * normalB1.y + arcCross.x * normalB1.x) + arcCross.z * normalB1.z;
            const f32 arcA0AgainstEdge = (arcA0.y * directionB.y + arcA0.x * directionB.x) + arcA0.z * directionB.z;
            const f32 arcA1AgainstEdge = (arcA1.y * directionB.y + arcA1.x * directionB.x) + arcA1.z * directionB.z;

            if (!(kArcTestEpsilon < crossAgainstB0 * arcA1AgainstEdge)) continue;
            if (!(crossAgainstB1 * crossAgainstB0 < -kArcTestEpsilon)) continue;
            if (!(arcA0AgainstEdge * arcA1AgainstEdge < -kArcTestEpsilon)) continue;

            // The axis: A's edge × B's (in B's frame), out of A
            const Vec3 endA = apply3(aInB, a.points[edgeA.v1]);
            const Vec3 vectorA{startA.x - endA.x, startA.y - endA.y, startA.z - endA.z};
            Vec3 axis{vectorB.z * vectorA.y - vectorB.y * vectorA.z, vectorB.x * vectorA.z - vectorB.z * vectorA.x,
                      vectorB.y * vectorA.x - vectorB.x * vectorA.y};
            const f32 axisLength = std::sqrt((axis.y * axis.y + axis.x * axis.x) + axis.z * axis.z);
            f32 separation = kPolytopeNoSeparation;

            if (!(axisLength < kMinAxisLength)) {
                axis = {axis.x / axisLength, axis.y / axisLength, axis.z / axisLength};
                const f32 outward = ((normalA1.y + normalA0.y) * axis.y + (normalA1.x + normalA0.x) * axis.x) +
                                    (normalA1.z + normalA0.z) * axis.z;
                if (outward < 0.0f) axis = {-axis.x, -axis.y, -axis.z};

                separation = dotYXZ3(axis, startB) - dotYXZ3(axis, startA);
            }

            if (most < separation && separation < 0.0f) {
                most = separation;
                best = {separation, i32(i), i32(j)};
            }
        }
    }

    return best;
}

SatResult querySat(const Frame& frameA, const Polytope& a, const Frame& frameB, const Polytope& b, bool edges) {
    // 0x8B86B0 (0.98 at 0xC9D2B8, 0.01 at 0xD25080)
    const FaceQuery facesOfA = queryFaces(frameA, a, frameB, b);
    if (0.0f < facesOfA.separation) return {kSatSeparated, facesOfA.face, -1, facesOfA.separation};

    const FaceQuery facesOfB = queryFaces(frameB, b, frameA, a);
    if (!(facesOfB.separation <= 0.0f)) return {kSatSeparated, -1, facesOfB.face, facesOfB.separation};

    if (edges) {
        const EdgeQuery edgePairs = queryEdges(frameA, a, frameB, b);
        if (facesOfA.separation * kFaceBiasScale + kFaceBiasOffset < edgePairs.separation &&
            facesOfB.separation * kFaceBiasScale + kFaceBiasOffset < edgePairs.separation)
            return {kSatEdgePair, edgePairs.edgeA, edgePairs.edgeB, edgePairs.separation};
    }

    if (facesOfB.separation * kFaceBiasScale + kFaceBiasOffset < facesOfA.separation)
        return {kSatFaceOfA, facesOfA.face, -1, facesOfA.separation};

    return {kSatFaceOfB, -1, facesOfB.face, facesOfB.separation};
}

u32 clipByPlane(ClipPoint* output, const ClipPoint* input, u32 pointCount, const ClipPlane& plane) {
    // 0x90F9D0 (its output limit, the second argument, isn't read)
    f32 distances[kClipMax];
    auto distanceToPlane = [&](const ClipPoint& point) {
        f32 distance = ((plane.d - point.x * plane.n.x) - point.y * plane.n.y) - point.z * plane.n.z;
        if (!(std::fabs(distance) - kClipPlaneEpsilon >= 0.0f)) distance = 0.0f;  // COMISS: a NaN too
        return distance;
    };

    for (u32 i = 0; i < pointCount; i++) distances[i] = distanceToPlane(input[i]);

    auto signOf = [](f32 value) { return u32(std::bit_cast<i32>(value) >> kSignBitShift); };
    u32 count = 0;
    u32 previousSign = signOf(distances[pointCount - 1]);
    u32 previous = pointCount - 1;

    for (u32 k = 0; k < pointCount; k++) {
        const f32 distance = distances[k];
        const u32 sign = signOf(distance);

        // The edge from the previous point to this one crosses the plane: its crossing point is output first
        if (sign != previousSign) {
            const f32 previousDistance = distances[previous];
            const f32 inverseSpan = 1.0f / (previousDistance - distance);
            const ClipPoint& from = input[previous];
            const ClipPoint& to = input[k];
            ClipPoint& crossing = output[count++];

            crossing.x = ((to.x - from.x) * previousDistance) * inverseSpan + from.x;
            crossing.y = ((to.y - from.y) * previousDistance) * inverseSpan + from.y;
            crossing.z = ((to.z - from.z) * previousDistance) * inverseSpan + from.z;
            crossing.w = (from.w & previousSign) | (to.w & sign);
        }

        // The point is inside when its distance's sign bit is clear (the integer is above -1)
        if (std::bit_cast<i32>(distance) > -1) output[count++] = input[k];

        previousSign = sign;
        previous = k;
    }

    return count;
}

u32 clipPolygon(ClipPoint* polygon, u32 pointCount, const ClipPlane* planes, u32 planeCount) {
    // 0x90F920: the first plane into one buffer, the others alternating between two, the last back
    // into the polygon
    ClipPoint bufferA[kClipMax];
    ClipPoint bufferB[kClipMax];
    u32 count = clipByPlane(bufferA, polygon, pointCount, planes[0]);

    if (count < 3) return 0;

    ClipPoint* current = bufferA;
    ClipPoint* other = bufferB;
    for (u32 planeIndex = 1; planeIndex + 1 < planeCount; planeIndex++) {
        count = clipByPlane(other, current, count, planes[planeIndex]);
        if (count < 3) return 0;

        ClipPoint* swapped = current;
        current = other;
        other = swapped;
    }

    count = clipByPlane(polygon, current, count, planes[planeCount - 1]);
    return count < 3 ? 0 : count;
}

u32 filterClipped(f32* separations, ClipPoint* polygon, u32 pointCount, const ClipPlane& plane, bool reduce) {
    // 0x90FDF0: the points on or below the plane and their separations
    const Vec3 normal = plane.n;
    const f32 offset = plane.d;
    u32 kept = 0;

    for (u32 i = 0; i < pointCount; i++) {
        const ClipPoint point = polygon[i];
        const f32 separation = ((point.x * normal.x + -offset) + point.y * normal.y) + point.z * normal.z;
        if (std::bit_cast<i32>(separation) < 1) {
            polygon[kept] = point;
            separations[kept] = separation;
            kept++;
        }
    }

    // 0x9102F0 (1e−4 at 0x38D1B717, squared): a point within it of an earlier one replaced by the
    // last
    for (u32 i = 0; i + 1 < kept; i++) {
        for (u32 j = i + 1; j < kept;) {
            const f32 dx = polygon[i].x - polygon[j].x;
            const f32 dy = polygon[i].y - polygon[j].y;
            const f32 dz = polygon[i].z - polygon[j].z;

            if (0.0f < ((kPointMergeDistance * kPointMergeDistance - dx * dx) - dy * dy) - dz * dz) {
                kept--;
                polygon[j] = polygon[kept];
                separations[j] = separations[kept];
                continue;
            }

            j++;
        }
    }

    // 0x90FED0: four kept
    if (reduce && kReducedPointCount < kept) {
        u32 pick[kReducedPointCount];
        pickFour(kept, [&](u32 i) { return Vec3{polygon[i].x, polygon[i].y, polygon[i].z}; }, normal, pick);
        const ClipPoint pickedPoints[kReducedPointCount] = {polygon[pick[0]], polygon[pick[1]], polygon[pick[2]],
                                                            polygon[pick[3]]};
        const f32 pickedSeparations[kReducedPointCount] = {separations[pick[0]], separations[pick[1]],
                                                           separations[pick[2]], separations[pick[3]]};

        for (u32 i = 0; i < kReducedPointCount; i++) {
            polygon[i] = pickedPoints[i];
            separations[i] = pickedSeparations[i];
        }

        kept = kReducedPointCount;
    }

    return kept;
}

namespace {

// The box's faces' points as indices into its eight points: +x, −z, −x, +z, −y, +y, four each (0xCB27BC)
constexpr u16 kBoxIndices[24] = {0, 1, 5, 4, 1, 2, 6, 5, 2, 3, 7, 6, 3, 0, 4, 7, 2, 1, 0, 3, 7, 4, 5, 6};

// The box's twelve edges (0xDB5930), each {point 0, point 1, face 0, face 1}
constexpr PolytopeEdge kBoxEdges[12] = {{4, 0, 3, 0}, {5, 1, 0, 1}, {6, 2, 1, 2}, {7, 3, 2, 3},
                                        {4, 5, 0, 5}, {5, 6, 1, 5}, {6, 7, 2, 5}, {7, 4, 3, 5},
                                        {0, 1, 0, 4}, {1, 2, 1, 4}, {2, 3, 2, 4}, {3, 0, 3, 4}};

}  // namespace

BoxPolytope::BoxPolytope(Vec3 halfExtents)
    : points{{halfExtents.x, -halfExtents.y, halfExtents.z},   {halfExtents.x, -halfExtents.y, -halfExtents.z},
             {-halfExtents.x, -halfExtents.y, -halfExtents.z}, {-halfExtents.x, -halfExtents.y, halfExtents.z},
             {halfExtents.x, halfExtents.y, halfExtents.z},    {halfExtents.x, halfExtents.y, -halfExtents.z},
             {-halfExtents.x, halfExtents.y, -halfExtents.z},  {-halfExtents.x, halfExtents.y, halfExtents.z}},
      faces{{{1, 0, 0}, halfExtents.x, kBoxFacePointCount, 0},   {{0, 0, -1}, halfExtents.z, kBoxFacePointCount, 4},
            {{-1, 0, 0}, halfExtents.x, kBoxFacePointCount, 8},  {{0, 0, 1}, halfExtents.z, kBoxFacePointCount, 12},
            {{0, -1, 0}, halfExtents.y, kBoxFacePointCount, 16}, {{0, 1, 0}, halfExtents.y, kBoxFacePointCount, 20}},
      polytope{points, faces, kBoxEdges, kBoxIndices, kBoxPointCount, kBoxFaceCount, kBoxEdgeCount} {}

}  // namespace LyN::MotionLibrary
