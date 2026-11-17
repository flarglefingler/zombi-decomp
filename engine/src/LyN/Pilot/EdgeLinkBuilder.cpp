#include "Pilot/EdgeLinkBuilder.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <utility>

#include "Gear/Logging/Log.h"
#include "Pilot/Geometry.h"
#include "Pilot/NavLinks.h"
#include "Pilot/NavMeshManager.h"

// EdgeLinkBuilder (source): Pilot's segment links ("edge links", a kind-1 navlink descriptor), and the geometry
// tests they are built from (docs/formats/nav.md 3.7).
//   EdgeLinkBuilder  turns one descriptor into its navlinks: the triangles along each of the two segments give
//                    sub-segments, and every source sub-segment is paired with every destination one (0x44CA90).
//   (free functions) the tests between a link's segment and a triangle: a segment against an edge, the edges a
//                    segment leaves a triangle by, the box about a segment against a triangle.
// Was: EdgeLinkBuilder.h / EdgeLinkBuilder.cpp (the builder), EdgeLinkGeometry.h / EdgeLinkGeometry.cpp (the geometry
// tests: the second half of this file and the second block of EdgeLinkBuilder.h).

namespace LyN::Pilot {

// Pilot's segment links (docs/formats/nav.md 3.7): the sub-links a kind-1 descriptor makes.
// 0x44CA90 with its callees; the registration of the records is NavMeshManager's (NavLinks.cpp).
namespace {

constexpr f32 kEps = 9.99999997e-07f;  // 0xD25058, 0xD251B0
constexpr f32 kFltMax = 3.40282347e+38f;

// A float written as its IEEE bit pattern, as the exe's data holds it. Not constexpr: a constexpr helper (or a named
// constant for the diagonal below) changes the code of boxAxes, so the diagonal's two patterns stay calls.
f32 bits(u32 value) {
    f32 result;
    std::memcpy(&result, &value, sizeof result);
    return result;
}

// The exe's float constants of the tests, each written as the IEEE bit pattern the exe holds (std::bit_cast of the hex)

// 0.0009, the square of 0.03 m: a sub-segment's least length squared
constexpr f32 kSegmentTolerance = std::bit_cast<f32>(u32(0x3a6bedfa));

// 0.99939, cos 2 degrees: the segment runs along the edge
constexpr f32 kAlongEdgeCosine = std::bit_cast<f32>(u32(0x3f7fd814));

// 0.86603, cos 30 degrees: a border edge this close in angle
constexpr f32 kBorderEdgeCosine = std::bit_cast<f32>(u32(0x3f5db3d7));

// 0xD25088, 0.05 rounded down: the box's least length and width
constexpr f32 kLeastBoxExtent = std::bit_cast<f32>(u32(0x3d4ccccc));

// Other thresholds of the tests (the meaning given where they are used)
// 0x44D8E0: a projection this close to an end is that end;
// 0x402ED0: a direction's z this close to the up axis' is along it
constexpr f32 kProjectionEps = 0.0001f;

// 0x44D8E0: a projection this far (2 cm) from both ends is well inside
constexpr f32 kWellInside = 0.02f;

// 0x44ECE0: the squared distance (5 mm) to an edge's line
constexpr f32 kOnEdgeSq = 2.5e-5f;

constexpr int kMeshIndexShift = 16;   // a triangle id holds its mesh's index in the high 16 bits
constexpr int kLinkIdMeshShift = 32;  // a link id holds the two meshes' indices in the high 32 bits
constexpr u8 kLinkFlagOneWay = 1;     // NavLink::flags bit 0 (docs/formats/nav.md 3.7)
constexpr u8 kLinkFlagActive = 2;     // NavLink::flags bit 1
constexpr u8 kAnyPatchType = 0xFF;    // BoxQuery::patchType: every patch type is accepted
constexpr u16 kNoNeighbour = 0xFFFF;  // the neighbour of a border edge: no triangle, no mesh
constexpr int kCorners = 3;           // a triangle's corners, and its edges
constexpr int kAxes = 3;              // a box's axes (x, y, z in its frame)

// The context 0x433B90 makes for 0x44CA90 (its +8, +0xC and +0x10)
struct Context {
    f32 tolerance = kSegmentTolerance;  // +8: a sub-segment must be longer than its square root, 0.03 m
    f32 maxDistance = kFltMax;          // +0xC: the ceiling of an endpoint's radius
};

// A sub-segment of a segment link's segment: the piece of it over one triangle (0x60 bytes)
struct Segment {
    u32 triangle = kNoTriangle;  // +0: the triangle
    Vec4 start, end;             // +0x10, +0x20: the piece's ends
    Vec4 normal;                 // +0x40: the triangle's normal, in the world
    f32 distanceSq = -1.0f;      // +0x50: squared distance of the link segment's middle to the piece's line
    bool moving = false;         // +0x54: the mesh moves with an actor
};

const NavMesh* meshOfTri(const NavMeshManager& meshes, u32 triangle) {
    return meshes.meshByIndex(u16(triangle >> kMeshIndexShift));
}

// The mesh frame's up axis: the third row of the matrix vt+0x14 returns (identity for a static mesh)
Vec4 meshUp(const NavMesh& mesh) { return mesh.isMoving() ? mesh.directionToWorld({0, 0, 1, 0}) : Vec4{0, 0, 1, 0}; }

// vt+0x7C with its flag: the triangle's three vertices, in the world
void worldVertices(const NavMesh& mesh, u16 index, Vec4 vertices[kCorners]) {
    const Triangle& triangle = *mesh.triangle(index);

    for (int i = 0; i < kCorners; i++) {
        vertices[i] = mesh.isMoving() ? mesh.toWorld(mesh.vertex(triangle.v[i])) : mesh.vertex(triangle.v[i]);
    }
}

// vt+0x78 (0x429CE0): the triangle's normal, in the world
Vec4 worldNormal(const NavMesh& mesh, u16 index) {
    const Vec4 normal = mesh.normal(index);

    return mesh.isMoving() ? mesh.directionToWorld(normal) : normal;
}

// 0x44EA20: a sub-segment kept when it's long enough and its line passes within the radius of
// the link segment's middle
void emit(const Context& context, Segment piece, const Vec4& linkStart, const Vec4& linkEnd, f32 radiusSq,
          std::vector<Segment>* out) {
    const Vec4 span = piece.start - piece.end;
    if (!(dot(span, span) > context.tolerance)) return;

    const Vec4 middle = (linkEnd - linkStart) * 0.5f + linkStart;
    const Vec4 direction = normalizeNewton(piece.end - piece.start);
    const f32 along = dot(middle - piece.start, direction);
    const Vec4 onLine = direction * along + piece.start;
    const Vec4 offset = onLine - middle;

    piece.distanceSq = dot(offset, offset);
    if (piece.distanceSq > radiusSq) return;

    out->push_back(piece);
}

// 0x44DB50: the pieces of the segment (linkStart, linkEnd) over the hit triangles
void clipHits(const NavMeshManager& meshes, const Context& context, const std::vector<u32>& hits, const Vec4& linkStart,
              const Vec4& linkEnd, f32 radiusSq, std::vector<Segment>* out) {
    for (const u32 hit : hits) {
        const NavMesh* mesh = meshOfTri(meshes, hit);
        if (!mesh) continue;

        const u16 index = u16(hit);
        Segment piece;
        piece.triangle = hit;
        piece.distanceSq = -1.0f;
        piece.normal = worldNormal(*mesh, index);

        const Vec4 up = meshUp(*mesh);
        if (nearlyEqual(up, Vec4{}, kEps)) continue;  // an up axis of nothing

        piece.moving = mesh->actorId() != -1;
        Vec4 vertices[kCorners];
        worldVertices(*mesh, index, vertices);

        // both ends put on the horizontal plane through the first vertex, along the mesh's up axis
        const Vec4 toStart = linkStart - vertices[0];
        const Vec4 start = (toStart - up * dot(toStart, up)) + vertices[0];
        const Vec4 toEnd = linkEnd - vertices[0];
        const Vec4 end = (toEnd - up * dot(toEnd, up)) + vertices[0];

        if (nearlyEqual(start, end, kEps)) continue;

        u8 count = 0;
        Vec4 points[2];
        if (pointInTriangle(vertices[0], vertices[1], vertices[2], start, kEps)) points[count++] = start;
        if (pointInTriangle(vertices[0], vertices[1], vertices[2], end, kEps)) points[count++] = end;

        if (count != 2) {
            const Vec4 delta = end - start;
            const f32 length = std::sqrt(dot(delta, delta));
            const Vec4 direction = delta / Vec4{length, length, length, length};

            if (!clipEdges(start, end, direction, length, vertices, &count, points)) {
                if (!borderEdge(*mesh, index, vertices, start, end, direction, length, &points[0], &points[1])) {
                    continue;
                }
            }
        }

        piece.start = points[0];
        piece.end = points[1];
        emit(context, piece, linkStart, linkEnd, radiusSq, out);
    }
}

// 0x44D5A0: a sub-segment goes when a nearer one (by distance) overlaps it
void dropCovered(std::vector<Segment>* list) {
    std::vector<Segment> kept;

    for (const Segment& piece : *list) {
        if (piece.distanceSq < kEps) {
            kept.push_back(piece);
            continue;
        }

        f32 limit = piece.distanceSq - kEps;
        if (!(limit > 0.0f)) limit = 0.0f;

        bool covered = false;
        for (const Segment& nearer : *list) {
            if (!(nearer.distanceSq < limit)) continue;

            const Vec4 nearerSpan = nearer.start - nearer.end;
            const Vec4 pieceSpan = piece.start - piece.end;
            const f32 nearerLength = std::sqrt(dot(nearerSpan, nearerSpan));
            const f32 pieceLength = std::sqrt(dot(pieceSpan, pieceSpan));
            u8 count = 0;
            Vec4 last{};

            if (segmentCovers(nearer.start, nearer.end, piece.start, &count, &last, nearerLength) ||
                segmentCovers(nearer.start, nearer.end, piece.end, &count, &last, nearerLength) ||
                segmentCovers(piece.start, piece.end, nearer.start, &count, &last, pieceLength) ||
                segmentCovers(piece.start, piece.end, nearer.end, &count, &last, pieceLength)) {
                covered = true;
                break;
            }
        }

        if (!covered) kept.push_back(piece);
    }

    if (kept.size() < list->size()) *list = std::move(kept);
}

// 0x44D2F0: the sub-segments over the triangles along the segment (first, second)
bool findSegments(const NavMeshManager& meshes, const Context& context, u8 layer, const PathEndpoint& first,
                  const PathEndpoint& second, std::vector<Segment>* out) {
    BoxQuery box;
    box.surface = first.surface;
    box.layer = layer;
    box.patchType = kAnyPatchType;
    box.areaMask = first.areaType;

    const Vec4 delta = second.pos - first.pos;
    const f32 length = std::sqrt(dot(delta, delta));
    const Vec4 direction = delta / Vec4{length, length, length, length};

    segmentBox(first.pos, direction, length, first.radius, &box);  // 0x401B30

    std::vector<u32> hits;
    meshes.queryBox(box, &hits);  // vt+0xC4
    if (hits.empty()) return false;

    clipHits(meshes, context, hits, first.pos, second.pos, first.radius * first.radius, out);
    if (out->empty()) return false;

    dropCovered(out);

    return true;
}

// A record before it's a navlink: its two sides and the hash its id carries
struct Record {
    NavLink::Side side[2];
    u32 hash = 0;
};

// 0x403E10: a side made of a sub-segment (put in the mesh's frame when it moves)
NavLink::Side makeSide(const NavMeshManager& meshes, const Segment& piece) {
    NavLink::Side side;
    side.tri = piece.triangle;
    side.p0 = piece.start;
    side.p1 = piece.end;

    const NavMesh* mesh = meshOfTri(meshes, piece.triangle);
    if (mesh && mesh->isMoving()) {
        side.p0 = mesh->toLocal(piece.start);
        side.p1 = mesh->toLocal(piece.end);
    }

    return side;
}

// 0x44C880: the hash of the record's navlink key
u32 recordHash(const NavMeshManager& meshes, const Record& record, const NavLinkDesc& desc) {
    NavLinkKey key;
    key.mesh[0] = meshOfTri(meshes, record.side[0].tri);
    key.mesh[1] = meshOfTri(meshes, record.side[1].tri);
    key.point[0] = record.side[0].p0;
    key.point[1] = record.side[1].p0;
    key.point[2] = record.side[0].p1;
    key.point[3] = record.side[1].p1;
    key.typeLo = desc.typeLo;
    key.typeHi = desc.typeHi;
    key.kind = desc.kind;
    key.oneWay = desc.oneWay;
    key.layer = desc.layer;

    return navLinkHash(key);
}

// 0x44DFD0 and 0x44F290: the record of a source sub-segment and a destination one, its sides
// turned so that they run opposite ways about the middles, kept unless one with its hash is held
void addPair(const NavMeshManager& meshes, const NavLinkDesc& desc, const Segment& source, const Segment& destination,
             std::vector<Record>* out) {
    const f32 t = 0.5f;
    const Vec4 sourceMiddle = (source.end - source.start) * t + source.start;
    const Vec4 destinationMiddle = (destination.end - destination.start) * t + destination.start;
    const Vec4 fromDestinationEnd = sourceMiddle - destination.end;
    const Vec4 fromDestinationStart = sourceMiddle - destination.start;
    Record record;

    record.side[0] = makeSide(meshes, source);
    record.side[1] = makeSide(meshes, destination);

    // side 0 is swapped when the other middle is on the normal's side of it
    const Vec4 startToMiddle = destinationMiddle - source.start;
    const Vec4 endToMiddle = destinationMiddle - source.end;
    if (dot(cross(startToMiddle, endToMiddle), source.normal) > 0.0f) {
        std::swap(record.side[0].p0, record.side[0].p1);
    }

    // side 1 when the first middle is against its normal
    if (0.0f > dot(cross(fromDestinationStart, fromDestinationEnd), destination.normal)) {
        std::swap(record.side[1].p0, record.side[1].p1);
    }

    record.hash = recordHash(meshes, record, desc);
    for (const Record& held : *out) {
        if (held.hash == record.hash) return;
    }

    out->push_back(record);
}

}  // namespace

bool EdgeLinkBuilder::build(const NavLinkDesc& descIn, std::vector<std::unique_ptr<NavLink>>* out) const {
    // 0x44CA90. The descriptor's four endpoints are the source segment's two and the destination's
    NavLinkDesc desc = descIn;
    const Context context;

    // 0x44EB20: each endpoint's radius, at least the first mesh near the first endpoint's erosion
    // distance, at most the context's ceiling
    {
        const PathEndpoint& first = desc.ends[0];
        std::vector<const NavMesh*> nearMeshes;
        meshes_.nearMeshes(first, &nearMeshes);  // 0x423590 (the organizer)

        if (!nearMeshes.empty()) {
            const f32 erosion = nearMeshes[0]->erosion();  // vt+0x60
            for (PathEndpoint& endpoint : desc.ends) {
                f32 radius = endpoint.radius;
                if (erosion > radius) {
                    radius = erosion;
                } else if (context.maxDistance < radius) {
                    radius = context.maxDistance;
                }

                endpoint.radius = radius;
            }
        }
    }

    std::vector<Segment> source, destination;
    if (!findSegments(meshes_, context, desc.layer, desc.ends[0], desc.ends[1], &source)) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9002,
                       "Navlink [0x%016llX] (%4.2f, %4.2f, %4.2f) source triangles not found",
                       (unsigned long long)desc.clientId, double(desc.ends[0].pos.x), double(desc.ends[0].pos.y),
                       double(desc.ends[0].pos.z));

        return false;
    }

    if (!findSegments(meshes_, context, desc.layer, desc.ends[2], desc.ends[3], &destination)) {
        Gear::logCoded("Pilot", Gear::Severity::Warning, 9003,
                       "Navlink [0x%016llX] (%4.2f, %4.2f, %4.2f) destination triangles not found",
                       (unsigned long long)desc.clientId, double(desc.ends[2].pos.x), double(desc.ends[2].pos.y),
                       double(desc.ends[2].pos.z));

        return false;
    }

    // 0x44CD90: by the edge mode. Mode 0 (what 0x401EE0 sets, so every link the LyN descriptors
    // make): every source sub-segment with every destination one (0x44E350)
    if (desc.edgeMode != 0) {
        return false;  // modes 1 and 2 (ClosestFit / Projection) aren't transcribed (OT-0474, OT-0576)
    }

    std::vector<Record> records;
    for (const Segment& sourcePiece : source) {
        for (const Segment& destinationPiece : destination) {
            addPair(meshes_, desc, sourcePiece, destinationPiece, &records);
        }
    }

    if (records.empty()) return false;

    for (const Record& record : records) {
        auto link = std::make_unique<NavLink>();
        link->side[0] = record.side[0];
        link->side[1] = record.side[1];
        link->typeLo = desc.typeLo;
        link->typeHi = desc.typeHi;
        link->clientId = desc.clientId;
        link->kind = desc.kind;
        link->state = desc.state;
        link->layer = desc.layer;
        link->flags = u8(kLinkFlagActive | (desc.oneWay ? kLinkFlagOneWay : 0));

        // 0x40EB20: the hash over the two meshes' indices
        const u32 meshIndices = (u32(record.side[0].tri >> kMeshIndexShift) << kMeshIndexShift) |
                                u32(record.side[1].tri >> kMeshIndexShift);
        link->id = (u64(meshIndices) << kLinkIdMeshShift) | record.hash;
        out->push_back(std::move(link));
    }

    return true;
}

// (The geometry part below uses `kEps` (0xD25058, 0xD251B0) and the float constants of the anonymous namespace above:
// the two sources each had an identical copy of `kEps` and of the `bits` helper, kept once.)

// The triangle against the box by the separating axis test (touching counts as meeting): the box's
// three axes, the triangle's normal and the nine edge cross products, in the box's frame.
// [I] 0x409690 clips the triangle against the box slab by slab; the result is the same overlap
// test, not its operation order (a triangle that only grazes the box can differ).
bool boxMeetsTriangle(const BoxQuery& box, const Vec4& corner0, const Vec4& corner1, const Vec4& corner2) {
    const f32 halfExtents[kAxes] = {box.half.x, box.half.y, box.half.z};
    f32 projected[kCorners][kAxes];  // each corner's coordinates in the box's frame
    const Vec4 corners[kCorners] = {corner0, corner1, corner2};

    for (int k = 0; k < kCorners; k++) {
        const Vec4 offset = corners[k] - box.centre;
        for (int a = 0; a < kAxes; a++) {
            projected[k][a] = dot(offset, box.axis[a]);
        }
    }

    // the box's own three axes
    for (int a = 0; a < kAxes; a++) {
        const f32 lo = std::min({projected[0][a], projected[1][a], projected[2][a]});
        const f32 hi = std::max({projected[0][a], projected[1][a], projected[2][a]});
        if (lo > halfExtents[a] || hi < -halfExtents[a]) return false;
    }

    f32 edges[kCorners][kAxes];  // the triangle's edges, in the box's frame
    for (int k = 0; k < kCorners; k++) {
        for (int a = 0; a < kAxes; a++) {
            edges[k][a] = projected[(k + 1) % kCorners][a] - projected[k][a];
        }
    }

    // an axis separates when the box's reach along it and the triangle's span along it are apart
    auto separated = [&](const f32 axis[kAxes]) {
        const f32 reach = halfExtents[0] * std::fabs(axis[0]) + halfExtents[1] * std::fabs(axis[1]) +
                          halfExtents[2] * std::fabs(axis[2]);
        f32 along[kCorners];

        for (int k = 0; k < kCorners; k++) {
            along[k] = axis[0] * projected[k][0] + axis[1] * projected[k][1] + axis[2] * projected[k][2];
        }

        return std::min({along[0], along[1], along[2]}) > reach || std::max({along[0], along[1], along[2]}) < -reach;
    };

    // the triangle's normal
    const f32 normalAxis[kAxes] = {edges[0][1] * edges[1][2] - edges[0][2] * edges[1][1],
                                   edges[0][2] * edges[1][0] - edges[0][0] * edges[1][2],
                                   edges[0][0] * edges[1][1] - edges[0][1] * edges[1][0]};

    if (separated(normalAxis)) return false;

    // each edge crossed with each of the box's axes
    for (int k = 0; k < kCorners; k++) {
        const f32 crossAxes[kAxes][kAxes] = {
            {0, -edges[k][2], edges[k][1]}, {edges[k][2], 0, -edges[k][0]}, {-edges[k][1], edges[k][0], 0}};
        for (const auto& axis : crossAxes) {
            if (separated(axis)) return false;
        }
    }

    return true;
}

// 0x44D8E0: whether point c, seen from the segment (a, b), adds to the overlap the caller is
// counting: the points the segment's ends or c's projection make are kept in `last`, up to two.
// `l` is the length the segment's inner part is weighed by. Returns the caller's final test (two
// points counted), and for a point projecting well inside the segment, true at once.
// (The exe's a, b, c, l are segmentStart, segmentEnd, point, length; the text above keeps the exe's letters.)
bool segmentCovers(const Vec4& segmentStart, const Vec4& segmentEnd, const Vec4& point, u8* count, Vec4* last,
                   f32 length) {
    const Vec4 along = segmentEnd - segmentStart;
    const f32 projection = dot(point - segmentStart, along);
    if (!(kProjectionEps < std::fabs(projection - 0.0f))) {  // c projects on a
        if (nearlyEqual(*last, segmentStart, kEps)) return *count == 2;

        ++*count;
        *last = segmentStart;

        return *count == 2;
    }

    if (0.0f > projection) return false;  // behind a

    const f32 lengthSq = dot(along, along);
    if (!(kProjectionEps < std::fabs(projection - lengthSq))) {  // c projects on b
        if (nearlyEqual(*last, segmentEnd, kEps)) return *count == 2;

        ++*count;
        *last = segmentEnd;

        return *count == 2;
    }

    if (projection > lengthSq) return false;  // beyond b

    const f32 t = projection / lengthSq;
    f32 nearEnd = t;
    if (t > 0.5f) nearEnd = 1.0f - t;
    if (nearEnd * length > kWellInside) return true;  // well inside

    const Vec4& end = t > 0.5f ? segmentEnd : segmentStart;
    if (nearlyEqual(*last, end, kEps)) return *count == 2;

    ++*count;
    *last = end;

    return *count == 2;
}

// 0x44DA90: the segment (a, b) of length len and the edge (v0, v1) of length elen overlap along
// their length: each one's ends against the other
// (a, b, v0, v1, len, elen are segmentStart, segmentEnd, edgeStart, edgeEnd, length, edgeLength.)
bool segmentsOverlap(const Vec4& segmentStart, const Vec4& segmentEnd, const Vec4& edgeStart, const Vec4& edgeEnd,
                     f32 length, f32 edgeLength) {
    u8 count = 0;
    Vec4 last{};
    if (segmentCovers(segmentStart, segmentEnd, edgeStart, &count, &last, length)) return true;
    if (segmentCovers(segmentStart, segmentEnd, edgeEnd, &count, &last, length)) return true;
    if (segmentCovers(edgeStart, edgeEnd, segmentStart, &count, &last, edgeLength)) return true;

    return segmentCovers(edgeStart, edgeEnd, segmentEnd, &count, &last, edgeLength);
}

// 0x44ECE0: where the segment (a, b) leaves the triangle: its crossings with the edges, or the
// edge it runs along, into pts[*count..1]. True once two points are held.
// (a, b, dir, len, v, pts are segmentStart, segmentEnd, direction, length, vertices, points.)
bool clipEdges(const Vec4& segmentStart, const Vec4& segmentEnd, const Vec4& direction, f32 length,
               const Vec4 vertices[kCorners], u8* count, Vec4 points[2]) {
    for (int edge = 0; edge < kCorners; edge++) {
        const Vec4 edgeStart = vertices[edge];
        const Vec4 edgeEnd = vertices[(edge + 1) % kCorners];
        const Vec4 edgeVector = edgeEnd - edgeStart;
        const f32 edgeLength = std::sqrt(dot(edgeVector, edgeVector));
        const Vec4 edgeDirection = edgeVector / Vec4{edgeLength, edgeLength, edgeLength, edgeLength};
        const f32 along = std::fabs(dot(direction, edgeDirection));

        if (!(along > kAlongEdgeCosine)) {  // not along the edge: where they cross
            Vec4 hit;
            if (segmentIntersectXY(segmentStart, segmentEnd, edgeStart, edgeEnd, &hit)) {
                if (*count != 0 && nearlyEqual(hit, points[0], kEps)) {
                    if (*count == 2) return true;
                    continue;
                }

                points[*count] = hit;
                ++*count;
            }
        } else {
            const Vec4 unit = normalizeNewton(edgeVector);
            const f32 t = dot(segmentStart - edgeStart, unit);
            const Vec4 onEdge = unit * t + edgeStart;
            const Vec4 offset = onEdge - segmentStart;

            if (dot(offset, offset) <= kOnEdgeSq) {  // a within 5 mm of the edge's line
                if (*count == 1) {
                    if (nearlyEqual(edgeStart, points[0], kEps)) {
                        if (segmentsOverlap(segmentStart, segmentEnd, edgeStart, edgeEnd, length, edgeLength)) {
                            points[*count] = edgeEnd;
                            ++*count;
                        }
                    } else if (nearlyEqual(edgeEnd, points[0], kEps)) {
                        if (segmentsOverlap(segmentStart, segmentEnd, edgeStart, edgeEnd, length, edgeLength)) {
                            points[*count] = edgeStart;
                            ++*count;
                        }
                    } else {
                        // the segment's end that isn't the held point, put on the edge
                        const Vec4& freeEnd = nearlyEqual(segmentStart, points[0], kEps) ? segmentEnd : segmentStart;
                        Vec4 closest;
                        f32 parameter = 0;

                        closestOnSegment(freeEnd, edgeStart, edgeEnd, &closest, &parameter);
                        if (!nearlyEqual(closest, freeEnd, kEps)) {
                            points[*count] = closest;
                            ++*count;
                        }
                    }
                } else {
                    f32 parameter = 0;
                    closestOnSegment(segmentStart, edgeStart, edgeEnd, &points[0], &parameter);
                    closestOnSegment(segmentEnd, edgeStart, edgeEnd, &points[1], &parameter);
                    *count = 2;
                }
            }
        }

        if (*count == 2) return true;
    }

    return false;
}

// 0x44F100: failing that, a border edge (no neighbour) within 30° of the segment that it
// overlaps is the sub-segment
bool borderEdge(const NavMesh& mesh, u16 triangle, const Vec4 vertices[kCorners], const Vec4& segmentStart,
                const Vec4& segmentEnd, const Vec4& direction, f32 length, Vec4* start, Vec4* end) {
    for (int edge = 0; edge < kCorners; edge++) {
        u16 neighbourMesh = kNoNeighbour, neighbourTriangle = kNoNeighbour;
        mesh.neighbour(triangle, u32(edge), &neighbourMesh, &neighbourTriangle);  // vt+0x70
        if (neighbourTriangle != kNoNeighbour) continue;

        const Vec4 edgeStart = vertices[edge];
        const Vec4 edgeEnd = vertices[(edge + 1) % kCorners];
        const Vec4 edgeVector = edgeEnd - edgeStart;
        const f32 edgeLength = std::sqrt(dot(edgeVector, edgeVector));
        const Vec4 edgeDirection = edgeVector / Vec4{edgeLength, edgeLength, edgeLength, edgeLength};

        if (kBorderEdgeCosine > std::fabs(dot(direction, edgeDirection))) continue;

        if (segmentsOverlap(segmentStart, segmentEnd, edgeStart, edgeEnd, length, edgeLength)) {
            *start = edgeStart;
            *end = edgeEnd;
            return true;
        }
    }

    return false;
}

// 0x402ED0 + 0x402CC0: the box's axes, the rows of a matrix whose second row is the direction and
// whose third starts as the up axis (or, along it, a diagonal), made orthonormal
void boxAxes(const Vec4& direction, Vec4 axis[kAxes]) {
    Vec4 up{0, 0, 1, 0};
    if (!(kProjectionEps < std::fabs(std::fabs(direction.z) - std::fabs(up.z)))) {
        // the diagonal's components: 0x3f3504f3 is 0.70711 (sqrt(0.5)), 0xbf3504f3 is -0.70711. They stay `bits`
        // calls: named constants for them compile to other instructions (a branchless select).
        const f32 sideways = 0.0f > direction.z ? bits(0x3f3504f3) : bits(0xbf3504f3);
        up = {0, sideways, bits(0x3f3504f3), 0};
    }

    const Vec4 y = normalizeNewton(direction);
    const Vec4 x = normalizeNewton(cross(y, up));
    const Vec4 z = normalizeNewton(cross(x, y));

    axis[0] = x;
    axis[1] = y;
    axis[2] = z;
}

void segmentBox(const Vec4& start, const Vec4& direction, f32 length, f32 radius, BoxQuery* box) {
    const f32 least = kLeastBoxExtent;
    const f32 boxLength = length > least ? length : least;
    const f32 width = radius > least ? radius : least;
    const f32 half = boxLength * 0.5f;

    box->centre = direction * half + start;
    box->half = {width, half, width, 0};
    boxAxes(direction, box->axis);
    for (int i = 0; i < kAxes; i++) {
        box->axis[i] = normalizeNewton(box->axis[i]);  // 0x405500
    }
}

}  // namespace LyN::Pilot
