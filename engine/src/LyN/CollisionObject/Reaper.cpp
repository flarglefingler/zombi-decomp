// The mesh reaper (COB_b_LaFaucheuse, 0x6B87A0 and the functions it calls), transcribed from the
// exe; built with -ffp-contract=off.
//   edgeRay / step    0x6B4E90 and 0x6B57E0: the walk across one triangle (which edge it leaves through)
//   crossEdge         0x6B7530: onto the neighbour across that edge, or a stop rule
//   reaperStartOnDynCol  0x6B87A0: the loop and the end (LAB_006B948E)
// Every function mirrors one exe routine and stays whole (-ffp-contract=off: no intermediates in the float
// expressions). Format and behaviour: docs/formats/physics.md, 2.4 (Max step).
#include "CollisionObject/Reaper.h"

#include <cmath>

namespace LyN::CollisionObject {

using Gear::Vec3;

namespace {

constexpr f32 kNoCrossing = -100000.0f;  // 0xC7C35000: no crossing

// edgeRay: a determinant under this is parallel; the position along the edge must lie in [kEdgeStartMin, kEdgeEndMax].
constexpr f32 kParallelEpsilon = 1e-5f;  // 0x6B4E90
constexpr f32 kEdgeStartMin = -1e-5f;    // 0x6B4E90
constexpr f32 kEdgeEndMax = 1.00001f;    // 0x6B4E90

// step: the walk direction is pushed into the plane along the other direction only when that one leans this much
// out of the plane (compared in double).
constexpr f64 kPushIntoPlaneMin = 0.001;  // 0x6B57E0

constexpr int kFrameElementCount = 16;  // a TrMatrix's 4x4 elements (0x490CB0, 0x4B5EF0)

// step's `info`: which edge the walk leaves through (0 AB, 1 AC, 2 BC), or kStepFailed.
constexpr u32 kEdgeAB = 0;
constexpr u32 kEdgeAC = 1;
constexpr u32 kEdgeBC = 2;
constexpr u32 kStepFailed = 0xFFFFFFFF;  // info when no edge is left through (the sign bit is the failure bit)
constexpr u32 kStepFailedBit = 0x80000000u;
constexpr u32 kEdgeMask = 0xFF;  // the edge number in info

constexpr u16 kNoPoint = 0xFFFF;  // no entry edge yet (the points of the edge the walk came in through)

Vec3 faceNormal(const Geometry& geometry, u32 element, u32 triangle) {
    const Geometry::Element& meshElement = geometry.elements[element];
    return triangle < meshElement.normals.size() ? meshElement.normals[triangle] : Vec3{};
}

// The z of a world normal, as the exe writes it: (x·0 + y·0) + z·1.
f32 upness(Vec3 normal) { return (normal.x * 0.0f + normal.y * 0.0f) + normal.z * 1.0f; }

// 0x6B4E90 with no origin and plane 0: where the 2D ray from the origin along `dir` (x, y) crosses
// the segment start + s·edge. Sets s and the distance along dir (3D); false when parallel or when
// s is outside [−1e-5, 1.00001].
bool edgeRay(Vec3 edge, Vec3 start, Vec3 dir, f32& s, f32& dist) {
    const Vec3 origin{0, 0, 0};
    dist = kNoCrossing;
    const f32 determinant = dir.x * edge.y - dir.y * edge.x;
    if (!(kParallelEpsilon <= std::fabs(determinant))) return false;

    s = ((origin.y - start.y) * dir.x - (origin.x - start.x) * dir.y) / determinant;
    if (kEdgeStartMin > s || s > kEdgeEndMax) return false;

    const Vec3 point{edge.x * s + start.x, edge.y * s + start.y, edge.z * s + start.z};
    dist = ((point.x - origin.x) * dir.x + (point.y - origin.y) * dir.y) + (point.z - origin.z) * dir.z;

    return true;
}

// 0x6B57E0: one triangle of the walk. In a frame on the triangle with the current point at the
// origin, the walk direction is whichever of dirA / dirB lies more in the plane, pushed into it
// along the other; returns the edge it leaves through (info 0 AB, 1 AC, 2 BC) with pA / pB set to
// that edge's ends and t the position along it. The edge the walk came in through isn't tested.
// (pointA / pointB / pointC are the triangle's corners in world space on entry; the exe's letters:
// a b c the corners, e the edge AB's direction, f its in-plane perpendicular, n the normal.)
bool step(Vec3 current, Vec3 dirA, Vec3 dirB, u16 indexA, u16 indexB, u16 indexC, Vec3& pointA, Vec3& pointB,
          Vec3& pointC, u16 entryPoint0, u16 entryPoint1, f32& t, u32& info, u8 iteration) {
    info = kEdgeAB;
    const Vec3 cornerA = pointA, cornerB = pointB, cornerC = pointC;
    const Vec3 edgeAB = cornerB - cornerA, edgeAC = cornerC - cornerA;
    Vec3 normal = LyN::Math::cross(edgeAB, edgeAC);
    const Vec3 edgeDirection = LyN::Math::normalized(edgeAB);

    normal = LyN::Math::normalized(normal);
    const f32 normalDotB = LyN::Math::dot(normal, dirB);
    const f32 normalDotA = LyN::Math::dot(normal, dirA);
    Vec3 inPlane, across;

    if (std::fabs(normalDotA) <= std::fabs(normalDotB)) {
        inPlane = dirA;
        across = dirB;
    } else {
        inPlane = dirB;
        across = dirA;
    }

    const Vec3 inPlanePerpendicular = LyN::Math::cross(normal, edgeDirection);
    LyN::Math::TrMatrix frame;  // rows e, f, n at the current point (0x490CB0, 0x4B5EF0)
    const Vec3 rows[3] = {edgeDirection, inPlanePerpendicular, normal};

    for (int i = 0; i < 3; i++) {
        frame.r[4 * i] = rows[i].x;
        frame.r[4 * i + 1] = rows[i].y;
        frame.r[4 * i + 2] = rows[i].z;
        frame.r[4 * i + 3] = 0;
    }

    for (int i = 0; i < kFrameElementCount; i++) frame.m[i] = frame.r[i];
    frame.t = current;
    frame.flags = 0;
    const LyN::Math::TrMatrix toFrame = LyN::Math::invert(frame);
    const Vec3 localA = LyN::Math::mulPoint(toFrame, cornerA);
    const Vec3 localB = LyN::Math::mulPoint(toFrame, cornerB);
    const Vec3 localC = LyN::Math::mulPoint(toFrame, cornerC);
    const Vec3 localInPlane = LyN::Math::mulVector(toFrame, inPlane);
    const Vec3 localAcross = LyN::Math::mulVector(toFrame, across);
    const f32 normalDotAcross = LyN::Math::dot(normal, across);
    Vec3 dir;

    if (kPushIntoPlaneMin <= f64(std::fabs(normalDotAcross))) {  // compared in double
        const Vec3 diff = localA - localInPlane;
        const f32 s = diff.z / localAcross.z;
        const Vec3 pushed{localAcross.x * s + localInPlane.x, localAcross.y * s + localInPlane.y,
                          localAcross.z * s + localInPlane.z};

        dir = LyN::Math::normalized(pushed);
    } else {
        dir = LyN::Math::normalized(localAcross);
    }

    const Vec3 localAB = localB - localA, localAC = localC - localA, localBC = localC - localB;
    f32 distanceAB = kNoCrossing, distanceAC = kNoCrossing, distanceBC = kNoCrossing;
    f32 positionAB = 0, positionAC = 0, positionBC = 0;

    // The edge the walk came in through (entryPoint0 / entryPoint1 are its two points) isn't tested.
    if (!((entryPoint0 == indexA && entryPoint1 == indexB) || (entryPoint0 == indexB && entryPoint1 == indexA))) {
        edgeRay(localAB, localA, dir, positionAB, distanceAB);
    }

    if (!((entryPoint0 == indexA && entryPoint1 == indexC) || (entryPoint0 == indexC && entryPoint1 == indexA))) {
        edgeRay(localAC, localA, dir, positionAC, distanceAC);
    }

    if (!((entryPoint0 == indexC && entryPoint1 == indexB) || (entryPoint0 == indexB && entryPoint1 == indexC))) {
        edgeRay(localBC, localB, dir, positionBC, distanceBC);
    }

    auto fail = [&] {
        info = kStepFailed;
        t = 0;
        return false;
    };

    if (distanceAB == kNoCrossing && distanceAC == kNoCrossing && distanceBC == kNoCrossing) return fail();

    bool flip = false;
    if (distanceAB < 0 && distanceAC < 0 && distanceBC < 0) {
        if (distanceAB != kNoCrossing) distanceAB = distanceAB * -1.0f;
        if (distanceAC != kNoCrossing) distanceAC = distanceAC * -1.0f;
        if (distanceBC != kNoCrossing) distanceBC = distanceBC * -1.0f;
        flip = true;
    }

    const bool inverse = flip && iteration == 0;
    if (0 <= distanceAB) {
        bool next = false;
        if (0 < distanceAC && !(inverse ? distanceAB < distanceAC : distanceAC < distanceAB)) next = true;
        if (!next && (distanceBC <= 0 || (inverse ? distanceAB < distanceBC : distanceBC < distanceAB))) {
            t = positionAB;
            return true;
        }
    }

    if (0 <= distanceAC) {
        bool next = false;
        if (0 < distanceAB && !(inverse ? distanceAC < distanceAB : distanceAB < distanceAC)) next = true;
        if (!next && (distanceBC <= 0 || (inverse ? distanceAC < distanceBC : distanceBC < distanceAC))) {
            info |= kEdgeAC;
            pointB = pointC;
            t = positionAC;
            return true;
        }
    }

    if (distanceBC < 0) return fail();
    if (0 < distanceAB && !(inverse ? distanceBC < distanceAB : distanceAB < distanceBC)) return fail();
    if (0 < distanceAC && !(inverse ? distanceBC < distanceAC : distanceAC < distanceBC)) return fail();
    info |= kEdgeBC;
    pointA = pointB;
    pointB = pointC;
    t = positionBC;

    return true;
}

// 0x6B7530: across edge `edge` (0 points 0-1, 1 points 0-2, 2 points 1-2) of (element, triangle)
// to the neighbour that has both points. Moves there (returns 1, `next` set) unless a stop rule
// fires; then `next` stays null and prev names the neighbour.
u32 crossEdge(u32& element, u32& triangle, u32 edge, const LyN::Math::TrMatrix& matrix, const Geometry& geometry,
              u32& prevElement, u32& prevTriangle, const std::array<u16, 3>*& next, const ReaperParams& params) {
    if (element == ReaperResult::kNone || triangle == ReaperResult::kNone) return 0;

    next = nullptr;
    const auto& triangleCorners = geometry.elements[element].triangles[triangle];
    const Vec3 currentNormal = faceNormal(geometry, element, triangle);
    u32 firstPoint, secondPoint;

    if (edge == kEdgeAB) {
        firstPoint = triangleCorners[0];
        secondPoint = triangleCorners[1];
    } else if (edge == kEdgeAC) {
        firstPoint = triangleCorners[0];
        secondPoint = triangleCorners[2];
    } else if (edge == kEdgeBC) {
        firstPoint = triangleCorners[1];
        secondPoint = triangleCorners[2];
    } else {
        return 0;
    }

    const Geometry::Adjacent& adjacent = geometry.adjacency()[element][triangle];
    bool stop = false;
    for (int k = 0; k < 3; k++) {
        const u16 neighbourElement = adjacent.elem[k];
        const u32 neighbourTriangle = adjacent.tri[k];
        if (neighbourElement == Geometry::Adjacent::kNoElement ||
            neighbourTriangle == Geometry::Adjacent::kNoTriangle) {
            continue;
        }

        const auto& other = geometry.elements[neighbourElement].triangles[neighbourTriangle];
        const bool hasFirst = other[0] == firstPoint || other[1] == firstPoint || other[2] == firstPoint;
        const bool hasSecond = other[0] == secondPoint || other[1] == secondPoint || other[2] == secondPoint;

        if (!(hasFirst && hasSecond)) continue;

        if (params.elementValue && neighbourElement != element) {
            element = ReaperResult::kNone;
            triangle = ReaperResult::kNone;
            prevElement = neighbourElement;
            prevTriangle = neighbourTriangle;
            if (!params.elementFlag) return 0;
            stop = true;
        }

        const Vec3 neighbourNormal = faceNormal(geometry, neighbourElement, neighbourTriangle);
        const f32 crease = (currentNormal.x * neighbourNormal.x + currentNormal.y * neighbourNormal.y) +
                           currentNormal.z * neighbourNormal.z;

        if (crease < params.creaseCos) {
            prevElement = neighbourElement;
            prevTriangle = neighbourTriangle;
            if (!params.creaseFlag) return 0;
            stop = true;
        }

        const f32 z = upness(LyN::Math::mulVector(matrix, neighbourNormal));
        const bool isFloor = params.floorCos < z || z < params.ceilingCos;
        if (params.floorValue && isFloor) {
            prevElement = neighbourElement;
            prevTriangle = neighbourTriangle;
            if (!params.floorFlag) return 0;
            stop = true;
        }

        if (params.wallValue && !isFloor) {
            prevElement = neighbourElement;
            prevTriangle = neighbourTriangle;
            if (!params.wallFlag) return 0;
            stop = true;
        }

        if (!stop) {
            element = neighbourElement;
            triangle = neighbourTriangle;
            next = &other;
        }

        return 1;
    }

    element = ReaperResult::kNone;
    triangle = ReaperResult::kNone;
    prevElement = ReaperResult::kNone;
    prevTriangle = ReaperResult::kNone;

    return 0;
}

}  // namespace

u32 reaperStartOnDynCol(const LyN::Math::TrMatrix& matrix, Vec3 start, Vec3 dirA, Vec3 dirB, const Geometry& geometry,
                        u32 element, u32 triangle, const ReaperParams& params, ReaperResult& result) {
    Vec3 current = start;
    const std::array<u16, 3>* currentTriangle = &geometry.elements[element].triangles[triangle];
    const std::array<u16, 3>* lastTriangle = nullptr;
    bool done = false;
    u32 returnFlag = 1;

    if (params.floorValue || params.wallValue) {
        const Vec3 normal = LyN::Math::mulVector(matrix, faceNormal(geometry, element, triangle));
        const f32 z = upness(normal);
        const bool isFloor = params.floorCos < z || z < params.ceilingCos;

        if ((isFloor && params.floorValue) || (!isFloor && params.wallValue)) {
            result.point = current;
            result.element = element;
            result.triangle = triangle;
            result.normal = result.nextNormal = normal;
            if (!(isFloor ? params.floorFlag : params.wallFlag)) return 0;
            done = true;
        }
    }

    if (done) return 1;

    const Vec3 origin = current;
    u8 iteration = 0;
    u16 entryPoint0 = kNoPoint, entryPoint1 = kNoPoint;
    u32 prevElement = ReaperResult::kNone, prevTriangle = ReaperResult::kNone;

    auto tooFar = [&] {
        return 0 < params.maxDistance &&
               params.maxDistance * params.maxDistance < LyN::Math::lengthSq(current - origin);
    };

    auto tooHigh = [&] { return 0 < params.maxHeight && params.maxHeight < std::fabs(current.z - origin.z); };

    for (;;) {
        if (tooFar()) {
            returnFlag = params.maxDistanceFlag;
            currentTriangle = nullptr;
            if (!params.maxDistanceFlag) break;
            done = true;
        }

        if (tooHigh()) {
            returnFlag = params.maxHeightFlag;
            currentTriangle = nullptr;
            break;
        }

        if (done) break;

        const auto& corners = *currentTriangle;
        Vec3 cornerA = LyN::Math::mulPoint(matrix, geometry.points[corners[0]]);
        Vec3 cornerB = LyN::Math::mulPoint(matrix, geometry.points[corners[1]]);
        Vec3 cornerC = LyN::Math::mulPoint(matrix, geometry.points[corners[2]]);
        Vec3 edgeStart = cornerA, edgeEnd = cornerB, thirdCorner = cornerC;
        f32 t = 0;
        u32 info = 0;

        if (!step(current, dirA, dirB, corners[0], corners[1], corners[2], edgeStart, edgeEnd, thirdCorner, entryPoint0,
                  entryPoint1, t, info, iteration)) {
            currentTriangle = nullptr;
        } else {
            if (!(info & kStepFailedBit)) {
                const u32 edge = info & kEdgeMask;
                if (edge == kEdgeAB) {
                    entryPoint0 = corners[0];
                    entryPoint1 = corners[1];
                } else if (edge == kEdgeAC) {
                    entryPoint0 = corners[0];
                    entryPoint1 = corners[2];
                } else if (edge == kEdgeBC) {
                    entryPoint0 = corners[1];
                    entryPoint1 = corners[2];
                }
            } else {
                entryPoint0 = entryPoint1 = kNoPoint;
            }

            const Vec3 along = edgeEnd - edgeStart;
            current = Vec3{along.x * t, along.y * t, along.z * t};
            current = {current.x + edgeStart.x, current.y + edgeStart.y, current.z + edgeStart.z};
            lastTriangle = currentTriangle;
            if (tooFar()) {
                returnFlag = params.maxDistanceFlag;
                currentTriangle = nullptr;
                if (!params.maxDistanceFlag) break;
                done = true;
            }

            if (tooHigh()) {
                returnFlag = params.maxHeightFlag;
                currentTriangle = nullptr;
                if (!params.maxHeightFlag) break;
                done = true;
            }

            returnFlag = crossEdge(element, triangle, info & kEdgeMask, matrix, geometry, prevElement, prevTriangle,
                                   currentTriangle, params);
            if (returnFlag != 0 && done) currentTriangle = nullptr;
        }

        iteration++;
        if (iteration == params.maxIterations - 1) currentTriangle = nullptr;
        if (!currentTriangle || params.maxIterations <= iteration) break;
    }

    // The end (LAB_006B948E)
    if (!currentTriangle && lastTriangle) {
        const auto& corners = *lastTriangle;
        const Vec3 cornerA = geometry.points[corners[0]];
        const Vec3 cornerB = geometry.points[corners[1]];
        const Vec3 cornerC = geometry.points[corners[2]];

        result.normal =
            LyN::Math::mulVector(matrix, LyN::Math::normalized(LyN::Math::cross(cornerB - cornerA, cornerC - cornerA)));
        if (prevElement == ReaperResult::kNone || prevTriangle == ReaperResult::kNone) {
            result.nextNormal = {};
            result.element = element;
            result.triangle = triangle;
        } else {
            result.nextNormal = LyN::Math::mulVector(matrix, faceNormal(geometry, prevElement, prevTriangle));
            result.element = prevElement;
            result.triangle = prevTriangle;
        }

        result.point = current;
        return returnFlag;
    }

    result.point = current;
    result.normal = result.nextNormal = {};
    result.element = result.triangle = ReaperResult::kNone;
    return 0;
}

}  // namespace LyN::CollisionObject
