#include "MotionLibrary/Shapes/Convex/ConvexPolytope.h"

#include <cmath>
#include <utility>

#include "CRuntime/Msvcr110.h"

// ConvexPolytope (source): the geometry a convex hull shape computes once, when it is made
// (docs/formats/motion_library.md 8.1).
//   - ConvexPolytope's constructor (0x917500) builds the faces: one per triangle, then every two neighbours that are
//     coplanar and convex together merged into one polygon, and the edges between the faces.
//   - distinctFacePlanes (0x8F9300) lists the triangles' distinct planes for the ray casts and the point tests.
//   - SupportMap::build and SupportMap::support (0x8FA840, 0x8F6720) build and read the table of the vertices that can
//     be furthest along a direction.
//   - vertexAverage, vertexDiameter and hullMass (0x8F87B0, 0x8F8970, 0x8F8C30) give the vertices' average, the largest
//     distance between two vertices, and the volume, the centre of mass and the inertia.
// Was: convex_polytope.cpp, face_planes.cpp, support_map.cpp, mass_properties.cpp.

namespace LyN::MotionLibrary {

namespace {

constexpr u32 kTriangleCorners = 3;  // a triangle's vertices

// The tolerance on two triangles' normals, per component, for them to be the same plane (0x8F9300)
constexpr f32 kFacePlaneTolerance = 1e-5f;

// The merge of two coplanar faces (0x917A40): the angle between the normals below which they merge (0.05 rad), and the
// distance a point may be from the merged polygon's plane or outside an edge's side plane (5e−4; 0x9178B0)
constexpr f32 kMergeAngle = 0.05f;
constexpr f32 kMergeDistance = 5e-4f;

// The component below which a triangle normal counts as zero and is not normalised (0x8F8A30)
constexpr f32 kZeroNormalComponent = 1e-10f;

// The distance, per component, below which two consecutive normals of a vertex's fan are the same (0x8F9B20)
constexpr f32 kFanNormalTolerance = 1e-6f;

// The fewest distinct normals a vertex's fan needs to make it a support candidate, and the fewest triangles (0x8F9B20)
constexpr u32 kMinFanNormals = 3;

// 0x8FAC00's key for a normal's angle: (angle + π) × 10430.219, which spans 16 bits
constexpr f32 kPiRadians = 3.1415927f;
constexpr f32 kAngleKeyScale = 10430.219f;

// CVTTSS2SI's range: a value outside it (or a NaN) gives the "integer indefinite", 0x80000000
constexpr f32 kTruncateLow = -2147483648.0f;
constexpr f32 kTruncateHigh = 2147483648.0f;
constexpr u32 kIntegerIndefinite = 0x80000000u;

// The lowest score of the support search over all the points (0x8F6720: −FLT_MAX)
constexpr f32 kLowestScore = -3.4028235e38f;

// The factors of 0x8F8C30's integrals: the volume 1/6, the centre 1/24, the squares 1/60 and the products 1/120
constexpr f32 kVolumeFactor = 0.16666667f;
constexpr f32 kCentreFactor = 0.041666668f;
constexpr f32 kSquareFactor = 0.016666668f;
constexpr f32 kProductFactor = 0.008333334f;

// A face as the builder keeps it (0x1C bytes, 0x917160): its plane, then its points in order
struct BuildFace {
    Vec3 normal;
    f32 offset = 0.0f;
    std::vector<u16> points;
};

// 0x917160: a face per triangle, its unit normal (b − a) × (c − a) and its offset at a (the triangle's corners a, b, c
// are named cornerA, cornerB and cornerC here and below)
std::vector<BuildFace> triangleFaces(const Vec3* points, const HullTriangle* triangles, u16 count) {
    std::vector<BuildFace> faces(count);

    for (u32 i = 0; i < count; i++) {
        const HullTriangle& triangle = triangles[i];
        const Vec3 cornerA = points[triangle.v[0]];
        const Vec3 cornerB = points[triangle.v[1]];
        const Vec3 cornerC = points[triangle.v[2]];
        const Vec3 edgeAB{cornerB.x - cornerA.x, cornerB.y - cornerA.y, cornerB.z - cornerA.z};
        const Vec3 edgeAC{cornerC.x - cornerA.x, cornerC.y - cornerA.y, cornerC.z - cornerA.z};
        const f32 normalX = edgeAB.y * edgeAC.z - edgeAB.z * edgeAC.y;
        const f32 normalY = edgeAB.z * edgeAC.x - edgeAB.x * edgeAC.z;
        const f32 normalZ = edgeAB.x * edgeAC.y - edgeAB.y * edgeAC.x;
        const f32 inverseLength = 1.0f / std::sqrt((normalY * normalY + normalX * normalX) + normalZ * normalZ);
        BuildFace& face = faces[i];

        face.normal = {normalX * inverseLength, normalY * inverseLength, normalZ * inverseLength};
        face.offset = (cornerA.y * face.normal.y + cornerA.x * face.normal.x) + cornerA.z * face.normal.z;
        face.points = {triangle.v[0], triangle.v[1], triangle.v[2]};
    }

    return faces;
}

// 0x917720: the first face from `first` with the edge to → from (its index counted from `first`), or −1
i32 findReverse(const std::vector<BuildFace>& faces, u32 first, u16 from, u16 to) {
    for (u32 i = first; i < faces.size(); i++) {
        const std::vector<u16>& facePoints = faces[i].points;
        const u32 pointCount = u32(facePoints.size());
        u32 previous = pointCount - 1;

        for (u32 j = 0; j < pointCount; j++) {
            if (facePoints[previous] == to && facePoints[j] == from) return i32(i - first);

            previous = j;
        }
    }

    return -1;
}

// 0x916FE0: each face's edges (from its last point round), those not already listed the other way, with the later
// face across them (the face itself when none)
std::vector<PolytopeEdge> faceEdges(const std::vector<BuildFace>& faces) {
    std::vector<PolytopeEdge> edges;

    for (u32 faceIndex = 0; faceIndex < faces.size(); faceIndex++) {
        const std::vector<u16>& facePoints = faces[faceIndex].points;
        const u32 pointCount = u32(facePoints.size());
        u32 previous = pointCount - 1;

        for (u32 j = 0; j < pointCount; j++) {
            const u16 from = facePoints[previous];
            const u16 to = facePoints[j];
            previous = j;
            bool listed = false;

            for (const PolytopeEdge& listedEdge : edges) {
                if (listedEdge.v0 == to && listedEdge.v1 == from) {
                    listed = true;
                    break;
                }
            }

            if (listed) continue;

            const i32 other = findReverse(faces, faceIndex + 1, from, to);
            edges.push_back({from, to, u16(faceIndex), u16(other + i32(faceIndex + 1))});
        }
    }

    return edges;
}

// 0x917780: i where points[i], points[i + 1] is the edge either way, or −1
i32 edgeIndex(const std::vector<u16>& facePoints, u16 vertex0, u16 vertex1) {
    const u32 pointCount = u32(facePoints.size());
    if (pointCount == 0) return -1;

    u32 previous = pointCount - 1;

    for (u32 j = 0; j < pointCount; j++) {
        const u16 from = facePoints[previous];
        const u16 to = facePoints[j];

        if ((vertex0 == from && vertex1 == to) || (vertex1 == from && vertex0 == to)) return i32(previous);

        previous = j;
    }

    return -1;
}

// 0x917DE0: the first polygon's points from the shared edge's far end round to before it, then the second's likewise
std::vector<u16> mergedPolygon(const std::vector<u16>& polygonA, const std::vector<u16>& polygonB, u16 vertex0,
                               u16 vertex1) {
    const i32 edgeInA = edgeIndex(polygonA, vertex0, vertex1);
    const i32 edgeInB = edgeIndex(polygonB, vertex0, vertex1);
    std::vector<u16> merged;
    const i32 countA = i32(polygonA.size());
    const i32 countB = i32(polygonB.size());

    for (i32 k = 0; k < countA - 1; k++) merged.push_back(polygonA[(k + edgeInA + 1) % countA]);
    for (i32 k = 0; k < countB - 1; k++) merged.push_back(polygonB[(k + edgeInB + 1) % countB]);

    return merged;
}

struct Plane {
    Vec3 normal;
    f32 offset = 0.0f;
};

// 0x917F80: Newell's normal, the offset at the points' average
Plane newellPlane(const std::vector<u16>& polygon, const Vec3* points) {
    f32 sumX = 0, sumY = 0, sumZ = 0;
    f32 normalX = 0, normalY = 0, normalZ = 0;
    const u32 pointCount = u32(polygon.size());
    u16 previous = polygon[pointCount - 1];

    for (u32 i = 0; i < pointCount; i++) {
        const Vec3 previousPoint = points[previous];
        const Vec3 currentPoint = points[polygon[i]];

        sumX = currentPoint.x + sumX;
        sumY = currentPoint.y + sumY;
        sumZ = currentPoint.z + sumZ;
        normalX = (currentPoint.z + previousPoint.z) * (previousPoint.y - currentPoint.y) + normalX;
        normalY = (previousPoint.z - currentPoint.z) * (currentPoint.x + previousPoint.x) + normalY;
        normalZ = (previousPoint.x - currentPoint.x) * (currentPoint.y + previousPoint.y) + normalZ;
        previous = polygon[i];
    }

    const f32 inverseLength = 1.0f / std::sqrt((normalX * normalX + normalY * normalY) + normalZ * normalZ);
    const f32 inverseCount = 1.0f / f32(pointCount);
    Plane plane;

    plane.normal = {normalX * inverseLength, inverseLength * normalY, inverseLength * normalZ};
    plane.offset = ((sumX * inverseCount) * plane.normal.x + (sumY * inverseCount) * plane.normal.y) +
                   (sumZ * inverseCount) * plane.normal.z;

    return plane;
}

// 0x9178B0: no point more than 5e−4 outside any edge's side plane (normal × edge, through it)
bool convexPolygon(const std::vector<u16>& polygon, const Vec3* points, const Plane& plane) {
    const u32 pointCount = u32(polygon.size());
    if (pointCount == 0) return true;

    const Vec3 planeNormal = plane.normal;
    u16 previous = polygon[pointCount - 1];

    for (u32 i = 0; i < pointCount; i++) {
        const u16 current = polygon[i];
        const Vec3 previousPoint = points[previous];
        const Vec3 currentPoint = points[current];
        const Vec3 edge{currentPoint.x - previousPoint.x, currentPoint.y - previousPoint.y,
                        currentPoint.z - previousPoint.z};
        f32 sideX = planeNormal.z * edge.y - planeNormal.y * edge.z;
        f32 sideY = planeNormal.x * edge.z - planeNormal.z * edge.x;
        f32 sideZ = planeNormal.y * edge.x - planeNormal.x * edge.y;
        const f32 inverseLength = 1.0f / std::sqrt((sideY * sideY + sideX * sideX) + sideZ * sideZ);

        sideX = sideX * inverseLength;
        sideY = sideY * inverseLength;
        sideZ = sideZ * inverseLength;

        const f32 sideOffset = (previousPoint.y * sideY + previousPoint.x * sideX) + previousPoint.z * sideZ;

        for (u16 vertex : polygon) {
            if (vertex == previous || vertex == current) continue;

            const Vec3 other = points[vertex];
            if (((other.y * sideY + other.x * sideX) + other.z * sideZ) - sideOffset > kMergeDistance) return false;
        }

        previous = current;
    }

    return true;
}

// 0x918140: an edge's first face when it is `from`, else its second
void relabel(std::vector<PolytopeEdge>& edges, u16 to, u32 from) {
    for (PolytopeEdge& edge : edges) {
        if (edge.f0 == from)
            edge.f0 = to;
        else if (edge.f1 == from)
            edge.f1 = to;
    }
}

// 0x917A40: from the last edge down, its two faces merged when their normals are within 0.05 rad
// (__libm_sse2_acosf), the merged polygon (0x917DE0) within 5e−4 of its Newell plane and convex: the edge dropped (the
// last one moved into its place), the first face given the polygon and the plane, the second face's place taken by
// the last face
void mergeCoplanar(std::vector<BuildFace>& faces, std::vector<PolytopeEdge>& edges, const Vec3* points) {
    for (i32 edgePosition = i32(edges.size()) - 1; edgePosition >= 0; edgePosition--) {
        const PolytopeEdge edge = edges[edgePosition];
        const u32 firstFace = edge.f0;
        const u32 secondFace = edge.f1;
        const Vec3 normal1 = faces[secondFace].normal;
        const Vec3 normal0 = faces[firstFace].normal;
        const f32 normalsDot = (normal1.x * normal0.x + normal1.y * normal0.y) + normal1.z * normal0.z;
        const f32 length1 = std::sqrt((normal1.x * normal1.x + normal1.y * normal1.y) + normal1.z * normal1.z);
        const f32 length0 = std::sqrt((normal0.x * normal0.x + normal0.y * normal0.y) + normal0.z * normal0.z);
        f32 cosine = normalsDot / (length1 * length0);

        if (-1.0f - cosine >= 0.0f) cosine = -1.0f;
        if (!(1.0f - cosine >= 0.0f)) cosine = 1.0f;
        if (!(kMergeAngle > LyN::CRuntime::libm_sse2_acosf(cosine))) continue;

        std::vector<u16> merged = mergedPolygon(faces[firstFace].points, faces[secondFace].points, edge.v0, edge.v1);
        const Plane plane = newellPlane(merged, points);
        bool flat = true;

        for (u16 vertex : merged) {
            const Vec3 point = points[vertex];
            const f32 distance =
                ((point.y * plane.normal.y + point.x * plane.normal.x) + point.z * plane.normal.z) - plane.offset;

            if (std::fabs(distance) > kMergeDistance) {
                flat = false;
                break;
            }
        }

        if (!flat || !convexPolygon(merged, points, plane)) continue;

        edges[edgePosition] = edges.back();
        edges.pop_back();
        faces[firstFace].normal = plane.normal;
        faces[firstFace].offset = plane.offset;
        faces[firstFace].points = merged;
        relabel(edges, u16(firstFace), secondFace);

        const u32 lastFace = u32(faces.size()) - 1;
        faces[secondFace].normal = faces[lastFace].normal;
        faces[secondFace].offset = faces[lastFace].offset;
        faces[secondFace].points = faces[lastFace].points;
        faces.pop_back();
        relabel(edges, u16(secondFace), lastFace);
    }
}

}  // namespace

// 0x917500
ConvexPolytope::ConvexPolytope(const Vec3* sourcePoints, u16 pointCount, const HullTriangle* triangles,
                               u16 triangleCount) {
    std::vector<BuildFace> built = triangleFaces(sourcePoints, triangles, triangleCount);
    edges = faceEdges(built);
    mergeCoplanar(built, edges, sourcePoints);
    points.assign(sourcePoints, sourcePoints + pointCount);
    faces.resize(built.size());
    u32 first = 0;

    for (u32 i = 0; i < built.size(); i++) {
        PolytopeFace& face = faces[i];

        face.normal = built[i].normal;
        face.offset = built[i].offset;
        face.count = u16(built[i].points.size());
        face.first = u16(first);
        indices.insert(indices.end(), built[i].points.begin(), built[i].points.end());
        first += u32(built[i].points.size());
    }

    view_ = {points.data(), faces.data(),      edges.data(),     indices.data(),
             pointCount,    u16(faces.size()), u16(edges.size())};
}

// 0x8F9300
std::vector<FacePlane> distinctFacePlanes(const Vec3* points, const HullTriangle* triangles, u16 indexCount) {
    std::vector<FacePlane> planes;

    for (u32 i = 0; i < indexCount; i += kTriangleCorners) {
        const HullTriangle& triangle = triangles[i / kTriangleCorners];
        const Vec3 cornerA = points[triangle.v[0]];
        const Vec3 cornerB = points[triangle.v[1]];
        const Vec3 cornerC = points[triangle.v[2]];
        const Vec3 edgeAB{cornerB.x - cornerA.x, cornerB.y - cornerA.y, cornerB.z - cornerA.z};
        const Vec3 edgeAC{cornerC.x - cornerA.x, cornerC.y - cornerA.y, cornerC.z - cornerA.z};
        const f32 normalX = edgeAB.y * edgeAC.z - edgeAB.z * edgeAC.y;
        const f32 normalY = edgeAB.z * edgeAC.x - edgeAB.x * edgeAC.z;
        const f32 normalZ = edgeAB.x * edgeAC.y - edgeAB.y * edgeAC.x;
        const f32 inverseLength = 1.0f / std::sqrt((normalY * normalY + normalX * normalX) + normalZ * normalZ);
        const Vec3 normal{normalX * inverseLength, normalY * inverseLength, normalZ * inverseLength};
        bool known = false;

        for (const FacePlane& plane : planes) {
            if (std::fabs(plane.normal.x - normal.x) <= kFacePlaneTolerance &&
                std::fabs(plane.normal.y - normal.y) <= kFacePlaneTolerance &&
                std::fabs(plane.normal.z - normal.z) <= kFacePlaneTolerance) {
                known = true;
                break;
            }
        }

        if (!known) planes.push_back({normal, cornerA});
    }

    return planes;
}

namespace {

// CVTTSS2SI: truncation, 0x80000000 for a NaN or out of range
i32 truncate(f32 value) {
    return (value >= kTruncateLow && value < kTruncateHigh) ? i32(value) : i32(kIntegerIndefinite);
}

// 0x8F8A30 (+0xFC, freed by 0x8FA480): (b − a) × (c − a), normalised unless every component is within 1e−10, turned
// away from the vertices' average
std::vector<Vec3> outwardNormals(const Vec3* points, const HullTriangle* triangles, u32 count, Vec3 average) {
    std::vector<Vec3> normals(count);

    for (u32 i = 0; i < count; i++) {
        const HullTriangle& triangle = triangles[i];
        const Vec3 cornerA = points[triangle.v[0]];
        const Vec3 cornerB = points[triangle.v[1]];
        const Vec3 cornerC = points[triangle.v[2]];
        const Vec3 edgeAB{cornerB.x - cornerA.x, cornerB.y - cornerA.y, cornerB.z - cornerA.z};
        const Vec3 edgeAC{cornerC.x - cornerA.x, cornerC.y - cornerA.y, cornerC.z - cornerA.z};
        Vec3 normal = LyN::MotionLibrary::cross(edgeAB, edgeAC);

        if (!(std::fabs(normal.x) <= kZeroNormalComponent) || !(std::fabs(normal.y) <= kZeroNormalComponent) ||
            !(std::fabs(normal.z) <= kZeroNormalComponent)) {
            const f32 inverseLength =
                1.0f / std::sqrt((normal.y * normal.y + normal.x * normal.x) + normal.z * normal.z);
            normal = {normal.x * inverseLength, normal.y * inverseLength, normal.z * inverseLength};
        }

        const f32 side = ((average.y - cornerA.y) * normal.y + (average.x - cornerA.x) * normal.x) +
                         (average.z - cornerA.z) * normal.z;
        if (side > 0.0f) normal = {-normal.x, -normal.y, -normal.z};

        normals[i] = normal;
    }

    return normals;
}

// 0x8FAC00's key: the normal's angle round the fan's axis in its frame (tangent, bitangent),
// (atan2(bitangent·normal, tangent·normal) + π) × 10430.219 truncated to 16 bits. The first normal's angle comes from
// __libm_sse2_atan2, the others' from the x87's FPATAN, each rounded to a float; the double atan2
// stands in for both (CRuntime/Msvcr110.h)
u16 angleKey(Vec3 normal, Vec3 tangent, Vec3 bitangent) {
    const f32 y = (bitangent.x * normal.x + bitangent.y * normal.y) + bitangent.z * normal.z;
    const f32 x = (tangent.x * normal.x + tangent.y * normal.y) + tangent.z * normal.z;
    const f32 angle = f32(LyN::CRuntime::libm_sse2_atan2(f64(y), f64(x)));

    return u16(truncate((angle + kPiRadians) * kAngleKeyScale));
}

// 0x8FAC00 (through 0x8FADC0, which always picks it): a bubble sort on the keys, stopping on a pass without a swap
void sortByAngle(std::vector<Vec3>& fan, Vec3 tangent, Vec3 bitangent) {
    const u32 count = u32(fan.size());
    if (count - 1 == 0) return;

    for (u32 pass = 0;;) {
        u16 previous = angleKey(fan[0], tangent, bitangent);
        if (count - pass <= 1) return;

        bool swapped = false;

        for (u32 i = 1; i < count - pass; i++) {
            const u16 key = angleKey(fan[i], tangent, bitangent);

            if (key < previous) {
                std::swap(fan[i - 1], fan[i]);
                swapped = true;
            } else {
                previous = key;
            }
        }

        if (!swapped) return;

        pass++;
        if (pass >= count - 1) return;
    }
}

// 0x8F9B20 up to the rasterisation: a vertex in at least three triangles, its normals' average the fan's axis, a
// tangent across it (the axis × the world axis it leans on least), the fan sorted round the axis and consecutive
// normals within 1e−6 per component merged; at least three distinct normals left make it a support candidate
bool cornerVertex(std::vector<Vec3> fan) {
    const u32 normalCount = u32(fan.size());
    if (normalCount == 0) return false;

    f32 sumX = 0.0f, sumY = 0.0f, sumZ = 0.0f;

    for (const Vec3& normal : fan) {
        sumX = sumX + normal.x;
        sumY = sumY + normal.y;
        sumZ = sumZ + normal.z;
    }

    if (normalCount < kMinFanNormals) return false;

    const f32 inverseCount = 1.0f / f32(f64(normalCount));
    Vec3 axis{inverseCount * sumX, inverseCount * sumY, inverseCount * sumZ};
    const f32 inverseAxisLength = 1.0f / std::sqrt((axis.y * axis.y + axis.x * axis.x) + axis.z * axis.z);

    axis = {axis.x * inverseAxisLength, axis.y * inverseAxisLength, axis.z * inverseAxisLength};

    const f32 absX = std::fabs(axis.x);
    const f32 absY = std::fabs(axis.y);
    const f32 absZ = std::fabs(axis.z);
    Vec3 tangent;

    if (!(absX >= absY) || !(absX >= absZ)) {
        if (!(absY >= absZ) || !(absY >= absX))
            tangent = {axis.y * 0.0f - axis.z * 0.0f, axis.z - axis.x * 0.0f, axis.x * 0.0f - axis.y};  // axis × X
        else
            tangent = {axis.y - axis.z * 0.0f, axis.z * 0.0f - axis.x, axis.x * 0.0f - axis.y * 0.0f};  // axis × Z
    } else {
        tangent = {axis.y * 0.0f - axis.z, axis.z * 0.0f - axis.x * 0.0f, axis.x - axis.y * 0.0f};  // axis × Y
    }

    const f32 inverseTangentLength =
        1.0f / std::sqrt((tangent.x * tangent.x + tangent.y * tangent.y) + tangent.z * tangent.z);
    tangent = {tangent.x * inverseTangentLength, tangent.y * inverseTangentLength, tangent.z * inverseTangentLength};

    Vec3 bitangent = LyN::MotionLibrary::cross(axis, tangent);
    const f32 inverseBitangentLength =
        1.0f / std::sqrt((bitangent.y * bitangent.y + bitangent.x * bitangent.x) + bitangent.z * bitangent.z);

    bitangent = {bitangent.x * inverseBitangentLength, bitangent.y * inverseBitangentLength,
                 bitangent.z * inverseBitangentLength};

    sortByAngle(fan, tangent, bitangent);

    u32 distinctCount = normalCount;

    for (u32 i = 0; i < distinctCount - 1; i++) {
        const Vec3 current = fan[i];
        const Vec3 next = fan[i + 1];

        if (std::fabs(current.x - next.x) <= kFanNormalTolerance &&
            std::fabs(current.y - next.y) <= kFanNormalTolerance &&
            std::fabs(current.z - next.z) <= kFanNormalTolerance) {
            fan.erase(fan.begin() + (i + 1));
            distinctCount--;
            i--;
        }
    }

    return distinctCount >= kMinFanNormals;
}

}  // namespace

// 0x8FA840(1): the grid (+0xC0 ...), the outward normals (0x8F8A30), each vertex's triangles (0x8F9FD0: a list per
// vertex, the latest triangle first), then each vertex's fan rasterised into the cells (0x8F88E0 -> 0x8F9B20 ->
// 0x8F95B0) and the cells' lists compacted (0x8FA0A0). With one cell every index clamps to it, so a candidate vertex
// (cornerVertex) joins that cell's list (at its head, 0x8F7E10 / 0x8F7E60), whatever its normals; finer grids, which
// nothing builds, aren't transcribed.
void SupportMap::build(const Vec3* points, u16 count, const HullTriangle* triangles, u32 triangleCount, Vec3 average) {
    resolution = 1;
    last = resolution - 1;
    half = f32(f64(resolution)) * 0.5f;

    const std::vector<Vec3> normals = outwardNormals(points, triangles, triangleCount, average);
    std::vector<std::vector<u32>> trianglesAround(count);

    for (u32 i = 0; i < triangleCount; i++)
        for (u32 k = 0; k < kTriangleCorners; k++) trianglesAround[triangles[i].v[k]].push_back(i);

    std::vector<u32> cellVertices;  // newest first

    for (u32 vertex = 0; vertex < count; vertex++) {
        std::vector<Vec3> fan;

        for (auto it = trianglesAround[vertex].rbegin(); it != trianglesAround[vertex].rend(); ++it)
            fan.push_back(normals[*it]);

        if (cornerVertex(std::move(fan))) cellVertices.insert(cellVertices.begin(), vertex);
    }

    // 0x8FA0A0: a list of one is stored in the cell itself, longer ones in `lists`
    cells.assign(1, 0);
    lists.clear();

    if (cellVertices.size() == 1) {
        cells[0] = cellVertices[0] * 2;
    } else if (cellVertices.size() > 1) {
        cells[0] = 1;

        for (u32 i = 0; i < cellVertices.size(); i++)
            lists.push_back(cellVertices[i] * 2 | (i + 1 == cellVertices.size() ? 1u : 0u));
    }
}

// 0x8F6720
u32 SupportMap::support(const Vec3* points, u32 count, Vec3 direction) const {
    if (cells.empty()) {
        f32 best = kLowestScore;
        u32 index = 0;

        for (u32 i = 0; i < count; i++) {
            const f32 score = (points[i].y * direction.y + points[i].x * direction.x) + points[i].z * direction.z;

            if (score > best) {
                best = score;
                index = i;
            }
        }

        return index;
    }

    const f32 cellScale =
        (1.0f / std::sqrt((direction.x * direction.x + direction.y * direction.y) + direction.z * direction.z)) * half;
    auto clampIndex = [this](f32 value) {
        i32 index = truncate(value);

        if (!(index > 0)) index = 0;

        return index < last ? index : last;
    };

    const i32 cellX = clampIndex(half + direction.x * cellScale);
    const i32 cellY = clampIndex(half + direction.y * cellScale);
    const i32 cellZ = clampIndex(half + direction.z * cellScale);
    const u32 cellValue = cells[u32((cellZ * resolution + cellY) * resolution + cellX)];

    if (!(cellValue & 1)) return cellValue >> 1;

    const u32* entry = &lists[cellValue >> 1];
    u32 index = *entry >> 1;
    f32 best = (points[index].y * direction.y + points[index].x * direction.x) + points[index].z * direction.z;

    while (!(*entry & 1)) {
        entry++;

        const u32 vertex = *entry >> 1;
        const f32 score =
            (points[vertex].y * direction.y + direction.x * points[vertex].x) + points[vertex].z * direction.z;

        if (score > best) {
            best = score;
            index = vertex;
        }
    }

    return index;
}

// 0x8F87B0 (the sum four points a turn, in order all the same)
Vec3 vertexAverage(const Vec3* points, u16 count) {
    f32 sumX = 0.0f, sumY = 0.0f, sumZ = 0.0f;

    for (u32 i = 0; i < count; i++) {
        sumX = points[i].x + sumX;
        sumY = points[i].y + sumY;
        sumZ = points[i].z + sumZ;
    }

    const f32 inverseCount = 1.0f / f32(count);

    return {inverseCount * sumX, sumY * inverseCount, sumZ * inverseCount};
}

// 0x8F8970: over each pair once
f32 vertexDiameter(const Vec3* points, u16 count) {
    f32 best = 0.0f;

    for (u32 i = 0; i < count; i++) {
        for (u32 j = i + 1; j < count; j++) {
            const f32 deltaX = points[i].x - points[j].x;
            const f32 deltaY = points[i].y - points[j].y;
            const f32 deltaZ = points[i].z - points[j].z;
            const f32 distanceSquared = (deltaX * deltaX + deltaY * deltaY) + deltaZ * deltaZ;

            if (distanceSquared > best) best = distanceSquared;
        }
    }

    return std::sqrt(best);
}

namespace {

// One axis' terms of a triangle with corners a, b, c along it: their sum, the quadratic
// quadratic = (a² + ab + b²) + (a + b + c)·c, the cubic (a²·a + (a² + ab + b²)·b) + quadratic·c, and each corner
// v's weight (sum + v)·v + quadratic for the product with the next axis
struct AxisTerms {
    f32 sum, quadratic, cubic, weightA, weightB, weightC;
};

AxisTerms axisTerms(f32 cornerA, f32 cornerB, f32 cornerC) {
    AxisTerms terms;
    const f32 sumAB = cornerA + cornerB;
    terms.sum = sumAB + cornerC;
    const f32 quadraticAB = sumAB * cornerB + cornerA * cornerA;
    terms.quadratic = terms.sum * cornerC + quadraticAB;
    terms.cubic = ((cornerA * cornerA) * cornerA + quadraticAB * cornerB) + terms.quadratic * cornerC;
    terms.weightA = (terms.sum + cornerA) * cornerA + terms.quadratic;
    terms.weightB = (terms.sum + cornerB) * cornerB + terms.quadratic;
    terms.weightC = (terms.sum + cornerC) * cornerC + terms.quadratic;

    return terms;
}

}  // namespace

// 0x8F8C30: each triangle's normal (b − a) × (c − a), unnormalised, turned away from the vertices' average; the sums
// of the volume's and the first and second moments' integrands; then the volume (×1/6), the centre (×1/24, over the
// volume) and the inertia about it (the squares ×1/60, the products ×1/120, moved to the centre).
// It mirrors one routine and stays whole: a cut would change how the compiler inlines axisTerms.
HullMass hullMass(const Vec3* points, const HullTriangle* triangles, u32 count, Vec3 average) {
    f32 sumVolume = 0;
    f32 sumCentreX = 0, sumCentreY = 0, sumCentreZ = 0;
    f32 sumSquareX = 0, sumSquareY = 0, sumSquareZ = 0;
    f32 sumProductXY = 0, sumProductYZ = 0, sumProductZX = 0;

    for (u32 i = 0; i < count; i++) {
        const HullTriangle& triangle = triangles[i];
        const Vec3 cornerA = points[triangle.v[0]];
        const Vec3 cornerB = points[triangle.v[1]];
        const Vec3 cornerC = points[triangle.v[2]];
        const Vec3 edgeAB{cornerB.x - cornerA.x, cornerB.y - cornerA.y, cornerB.z - cornerA.z};
        const Vec3 edgeAC{cornerC.x - cornerA.x, cornerC.y - cornerA.y, cornerC.z - cornerA.z};
        Vec3 normal = LyN::MotionLibrary::cross(edgeAB, edgeAC);
        const f32 side = ((cornerA.y - average.y) * normal.y + (cornerA.x - average.x) * normal.x) +
                         (cornerA.z - average.z) * normal.z;

        if (0.0f > side) normal = {-normal.x, -normal.y, -normal.z};

        const AxisTerms axisX = axisTerms(cornerA.x, cornerB.x, cornerC.x);
        const AxisTerms axisY = axisTerms(cornerA.y, cornerB.y, cornerC.y);
        const AxisTerms axisZ = axisTerms(cornerA.z, cornerB.z, cornerC.z);

        sumVolume = normal.x * axisX.sum + sumVolume;
        sumCentreX = normal.x * axisX.quadratic + sumCentreX;
        sumCentreY = normal.y * axisY.quadratic + sumCentreY;
        sumCentreZ = normal.z * axisZ.quadratic + sumCentreZ;
        sumSquareX = axisX.cubic * normal.x + sumSquareX;
        sumSquareY = axisY.cubic * normal.y + sumSquareY;
        sumSquareZ = axisZ.cubic * normal.z + sumSquareZ;
        sumProductXY =
            ((axisX.weightA * cornerA.y + axisX.weightB * cornerB.y) + axisX.weightC * cornerC.y) * normal.x +
            sumProductXY;
        sumProductYZ =
            ((axisY.weightA * cornerA.z + axisY.weightB * cornerB.z) + axisY.weightC * cornerC.z) * normal.y +
            sumProductYZ;
        sumProductZX =
            ((axisZ.weightA * cornerA.x + axisZ.weightB * cornerB.x) + axisZ.weightC * cornerC.x) * normal.z +
            sumProductZX;
    }

    HullMass mass;
    const f32 volume = sumVolume * kVolumeFactor;
    const f32 centreMomentX = sumCentreX * kCentreFactor;
    const f32 centreMomentY = sumCentreY * kCentreFactor;
    const f32 centreMomentZ = sumCentreZ * kCentreFactor;
    const f32 squareX = sumSquareX * kSquareFactor;
    const f32 squareY = sumSquareY * kSquareFactor;
    const f32 squareZ = sumSquareZ * kSquareFactor;
    const f32 productXY = sumProductXY * kProductFactor;
    const f32 productYZ = sumProductYZ * kProductFactor;
    const f32 productZX = sumProductZX * kProductFactor;
    const f32 inverseVolume = 1.0f / volume;
    const Vec3 centre{inverseVolume * centreMomentX, centreMomentY * inverseVolume, centreMomentZ * inverseVolume};

    mass.volume = volume;
    mass.centre = centre;

    const f32 inertiaXY = -(productXY - (centre.x * volume) * centre.y);
    const f32 inertiaYZ = -(productYZ - (centre.y * volume) * centre.z);
    const f32 inertiaZX = -(productZX - (centre.z * volume) * centre.x);

    mass.inertia.row[0] = {(squareZ + squareY) - (centre.z * centre.z + centre.y * centre.y) * volume, inertiaXY,
                           inertiaZX};
    mass.inertia.row[1] = {inertiaXY, (squareZ + squareX) - (centre.x * centre.x + centre.z * centre.z) * volume,
                           inertiaYZ};
    mass.inertia.row[2] = {inertiaZX, inertiaYZ,
                           (squareY + squareX) - (centre.y * centre.y + centre.x * centre.x) * volume};

    return mass;
}

}  // namespace LyN::MotionLibrary
