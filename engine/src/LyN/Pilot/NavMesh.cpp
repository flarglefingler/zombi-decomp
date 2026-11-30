#include "Pilot/NavMesh.h"

#include <algorithm>
#include <cmath>

#include "Gear/Logging/Log.h"
#include "Pilot/NavMeshManager.h"
#include "Resource/ResourceContainer.h"
#include "Pilot/EdgeLinkBuilder.h"
#include "Pilot/Geometry.h"

// NavMesh (source): the Pilot navmesh, in three parts. The load reads a mesh from a .nav's Pilot blob (what the exe
// reads and ignores is skipped by size) and builds its bounds; place and normal are the small queries on it. The box
// query (vt+0x8C) lists the triangles that meet an oriented box. The locate (vt+0x84) puts a request's endpoint on
// the mesh: a ray first, then the nearest triangle within the endpoint's radius. docs/formats/nav.md.
// Was: nav_mesh.cpp (the load and the mesh), nav_mesh_query.cpp (the box query), NavMeshLocate.cpp (the locate).
// The frame of a moving mesh (NavMesh::frame and the conversions) stays in NavMeshFrame.cpp, which is built without
// -ffp-contract=off.

namespace LyN::Pilot {

namespace {

// The versions of the .nav's Pilot blob the load tests (0x427570).
constexpr u32 kMinSupportedVersion = 0x82;  // below it the mesh "needs rebuilding"
constexpr u32 kWordVersion = 0x83;          // from it the word at +0x118 is read
constexpr u32 kMinReadableVersion = 0x84;   // below it a Pilot navmesh isn't read (0x430F90)
constexpr u32 kShortEdgeVersion = 0x85;     // from it an edge record's head is shorter

// The only area type size the load accepts.
constexpr u32 kAreaTypeSize = 1;

// The sentinel the tile set's first word holds when there is no tile (0x4333F0).
constexpr u32 kNoTileSet = 0xFFFFFFFF;

// The multistate's stage that means there is nothing more to read (0x427D90).
constexpr u16 kNoMultiStateStage = 0xFFFF;

// A triangle reference on disk that means none: its triangle half, and its mesh id (0x4066A0).
constexpr u16 kNoTriangleHalf = 0xFFFF;
constexpr u64 kNoMeshId = ~u64(0);

// The valence of a vertex is its low 7 bits (0x450BE0).
constexpr u32 kValenceMask = 0x7F;

// Sizes of the pieces the load skips because the exe reads them and the shipped data holds none (bytes).
// The Pilot stream adapter's types: bools are u32 (0xBC62F0).
constexpr size_t kVec3Bytes = 12;                      // three f32
constexpr size_t kTriangleRefBytes = 2 + 8;            // a u16 triangle and a u64 mesh id (0x4066A0)
constexpr size_t kNavLinkSideValuesBytes = 4 * 4 + 4;  // Surface, Backlength, Length, Radius, InactiveMesh
constexpr size_t kNavLinkSideHintBytes = 2 + 8;        // HintNavIndex

// Layer .. HintTriSide, the rest of a side (0x401620)
constexpr size_t kNavLinkSideTailBytes = 1 + 8 + 4 + 1 + 1 + 4 + 4 + 1;

// The head of a Pilot navlink (0x437710), and its tail after the two ends
constexpr size_t kNavLinkHeadBytes = 8 + 8 + 4 + 8 + 4 + 1 + 1;
constexpr size_t kNavLinkEndCount = 2;
constexpr size_t kNavLinkTailBytes = 4 + 4 + 8 + 1;

// The tile set (0x4333F0): its head after the sentinel, then the tile
constexpr size_t kTileSetBytes = 4 + 4 + 12 + 4;
constexpr size_t kTileBytes = 4 + 4;

// The lists of entries that are empty in the shipped data, one entry each (bytes)
constexpr size_t kEntry0xE0Bytes = 8;         // +0xE0
constexpr size_t kMultiStateEntryBytes = 4;   // the multistate (0x427D90)
constexpr size_t kBorderHeadBytes = 2;        // MultiStateStitchBorders: an id, then the points
constexpr size_t kBorderPointBytes = 24;      // a point of a border
constexpr size_t kGeometryExtraBytes = 4;     // after the vertices
constexpr size_t kLink0x1E0Bytes = 2;         // +0x1E0
constexpr size_t kList0x448680HeadBytes = 2;  // 0x448680: an id, then the entries
constexpr size_t kList0x448680EntryBytes = 4;
constexpr size_t kEntry0xF0Bytes = 2;         // +0xF0 (0x430F30)

// An edge record (+0x54, 0x404780): the head by version, then the tail
constexpr size_t kEdgeHeadShortBytes = 10 + 1 + 4 + 4;
constexpr size_t kEdgeHeadLongBytes = 4 + 4 + 12 + 12 + 10 + 1;
constexpr size_t kEdgeTailBytes = 10 + 10 + 4 + 4 + 8 + 4;

// The triangle flag bits of Triangle::flags (+0x1A, 0x436CE0): bits 0..2 are the file's edge flags.
constexpr u8 kFlagImpassable = 8;     // bit 3
constexpr u8 kFlagAreaTested = 0x10;  // bit 4: the area type is tested

// A triangle's side count (the vertices and the edges).
constexpr u32 kTriangleSides = 3;

// An endpoint's flags (+0x47): bit 0 RejectBackface.
constexpr u8 kEndpointRejectBackface = 1;

constexpr f32 kFltMax = 3.40282347e+38f;
constexpr f32 kEps = 9.99999997e-07f;  // 0xD25058

// A later hit must be nearer than the best by this much along the ray (0xD25064).
constexpr f32 kNearerHitMargin = 9.99999975e-05f;

// The direction is vertical when its z is above the cosine of 5 degrees.
constexpr f32 kVerticalCosine = 0.9961947f;

// How far the near search moves its point toward the triangle's centre at most (m).
constexpr f32 kNearStepLimit = 0.0199999996f;

// "No triangle" for the nearest search's best, a triangle index.
constexpr u32 kNoBestTriangle = 0xFFFF;

// The Pilot stream adapter's reads (vtable 0xD1C758): little-endian, bools as u32 (0xBC62F0).
u64 readU64(LyN::Resource::Reader& reader) {
    const u64 low = reader.readU32();

    return low | (u64(reader.readU32()) << 32);
}

bool readBool(LyN::Resource::Reader& reader) { return reader.readU32() != 0; }

Vec4 readVec3(LyN::Resource::Reader& reader) {
    Vec4 vector;
    vector.x = reader.readF32();
    vector.y = reader.readF32();
    vector.z = reader.readF32();

    return vector;
}

// 0x4066A0: u16 triangle, u64 mesh id; kept as (mesh index << 16) | triangle
u32 readTriRef(LyN::Resource::Reader& reader, u64 ownId, u16 ownIndex, NavMeshManager& manager) {
    const u16 triangle = reader.readU16();
    const u64 meshId = readU64(reader);
    if (triangle == kNoTriangleHalf || meshId == kNoMeshId) return kNoTriangle;

    // [I] a reference to another mesh is resolved by the manager's index of that id (none in the
    // shipped data, which has no cross-mesh neighbours: docs/formats/nav.md 2.1)
    const u16 meshIndex = meshId == ownId ? ownIndex : manager.indexFor(meshId);

    return (u32(meshIndex) << NavMesh::kMeshIndexShift) | triangle;
}

// 0x401620: one side of a Pilot navlink extremity (none in the shipped data)
void skipSide(LyN::Resource::Reader& reader) {
    reader.skip(2 * kVec3Bytes);  // two vec3
    reader.skip(kNavLinkSideValuesBytes);
    reader.skip(kNavLinkSideHintBytes);  // HintNavIndex
    reader.skip(kNavLinkSideTailBytes);  // Layer .. HintTriSide
}

// 0x437710: a Pilot navlink (none in the shipped data)
void skipPilotNavLink(LyN::Resource::Reader& reader) {
    reader.skip(kNavLinkHeadBytes);
    for (size_t end = 0; end < kNavLinkEndCount; end++) {
        reader.skip(kTriangleRefBytes);  // ref
        reader.skip(2 * kVec3Bytes);     // vec3, vec3
        skipSide(reader);
        skipSide(reader);
    }

    reader.skip(kNavLinkTailBytes);
}

}  // namespace

std::unique_ptr<NavMesh> NavMesh::load(LyN::Resource::Reader& reader, NavMeshManager& manager) {
    auto mesh = std::make_unique<NavMesh>();
    NavMesh& navMesh = *mesh;
    navMesh.version_ = reader.readU32();  // +0x20C
    if (navMesh.version_ < kMinSupportedVersion)
        throw Gear::LoadError(
            "Attempting to load navmesh version that is no longer supported, navmesh needs rebuilding.");

    navMesh.id_ = readU64(reader);  // +0xB8
    if (manager.mesh(navMesh.id_))
        throw Gear::LoadError(
            Gear::format("Try to load a NavMesh with an already registered MeshID. You have to destroy "
                         "the NavMesh 0x%016llX before loading a new one with the same MeshID",
                         (unsigned long long)navMesh.id_));

    if (reader.readU32() != kAreaTypeSize)
        throw Gear::LoadError("Attempting to load navmesh saved with a different areatype size.");

    const u16 index = manager.indexFor(navMesh.id_);  // +0xB0 = vt+0x30(id)
    navMesh.index_ = index;
    for (u32 count = reader.readU32(); count; count--) reader.skip(kEntry0xE0Bytes);  // +0xE0 [empty in the data]

    if (reader.readU32() != kNoTileSet) {  // the tile set (0x4333F0) and the tile [none]
        reader.skip(kTileSetBytes);
        reader.skip(kTileBytes);
    }

    // the multistate (0x427D90) [none]
    const u16 multiStateId = reader.readU16();
    const u16 multiStateStage = reader.readU16();
    if (multiStateId && multiStateStage != kNoMultiStateStage)
        for (u32 count = reader.readU32(); count; count--) reader.skip(kMultiStateEntryBytes);

    for (u32 count = reader.readU32(); count; count--) {  // MultiStateStitchBorders [none]
        reader.skip(kBorderHeadBytes);
        for (u32 k = reader.readU32(); k; k--) reader.skip(kBorderPointBytes);
    }

    // the geometry (+0x10, 0x43C320): vertices (0x450BE0: x, y, z, then w 0; the valence's 7 bits)
    navMesh.vertices_.resize(reader.readU32());
    for (Vertex& vertex : navMesh.vertices_) {
        vertex.pos = readVec3(reader);
        vertex.valence = reader.readU32() & kValenceMask;
    }

    for (u32 count = reader.readU32(); count; count--) reader.skip(kGeometryExtraBytes);  // [empty]

    // the triangles (+0x14, 0x4342D0)
    navMesh.triangles_.resize(reader.readU32());
    for (Triangle& triangle : navMesh.triangles_) {
        for (u32& vertexIndex : triangle.v) vertexIndex = reader.readU32();
        for (u32& neighbour : triangle.neighbour) neighbour = readTriRef(reader, navMesh.id_, index, manager);
        for (int i = 0; i < 3; i++)
            if (readBool(reader)) triangle.flags |= u8(1u << i);

        triangle.centre = readVec3(reader);
        triangle.areaType = reader.readU8();
        triangle.mask = reader.readU8();
    }

    for (u32 count = reader.readU32(); count; count--)
        skipPilotNavLink(reader);  // GlobalNavLinksManager (0x41BF60) [none]
    for (u32 count = reader.readU32(); count; count--) reader.skip(kLink0x1E0Bytes);  // +0x1E0 [empty]
    for (u32 count = reader.readU32(); count; count--) {                              // 0x448680 [empty]
        reader.skip(kList0x448680HeadBytes);
        for (u32 k = reader.readU32(); k; k--) reader.skip(kList0x448680EntryBytes);
    }

    navMesh.actorId_ = i32(reader.readU32());  // +0x114
    navMesh.kind_ = i32(reader.readU32());     // +0x11C
    for (f32& element : navMesh.matrix_) element = reader.readF32();  // +0x120, column by column (0x427A20)
    if (navMesh.version_ >= kWordVersion) navMesh.word118_ = reader.readU32();  // +0x118
    if (navMesh.version_ < kMinReadableVersion)
        throw Gear::LoadError(".nav: a Pilot navmesh below 0x84 (0x430F90) isn't read");

    for (u32 count = reader.readU32(); count; count--) reader.skip(kEntry0xF0Bytes);  // +0xF0 (0x430F30) [empty]
    for (u32 count = reader.readU32(); count; count--) {  // edge records (+0x54, 0x404780) [none]
        if (navMesh.version_ >= kShortEdgeVersion)
            reader.skip(kEdgeHeadShortBytes);
        else
            reader.skip(kEdgeHeadLongBytes);

        reader.skip(kEdgeTailBytes);
    }

    navMesh.agentRadius_ = reader.readF32();  // +0x1E8
    navMesh.agentHeight_ = reader.readF32();
    navMesh.cellSize_ = reader.readF32();
    navMesh.cellHeight_ = reader.readF32();
    readBool(reader);                  // +0x1E4
    navMesh.layer_ = reader.readU8();  // +0x1F8
    readBool(reader);                  // +7
    readBool(reader);                  // +8

    if (!navMesh.vertices_.empty()) {
        navMesh.min_ = navMesh.max_ = navMesh.vertices_[0].pos;
        for (const Vertex& vertex : navMesh.vertices_) {
            navMesh.min_ = {std::min(navMesh.min_.x, vertex.pos.x), std::min(navMesh.min_.y, vertex.pos.y),
                            std::min(navMesh.min_.z, vertex.pos.z), 0};
            navMesh.max_ = {std::max(navMesh.max_.x, vertex.pos.x), std::max(navMesh.max_.y, vertex.pos.y),
                            std::max(navMesh.max_.z, vertex.pos.z), 0};
        }
    }

    return mesh;
}

f32 NavMesh::erosion() const {
    // 0x426AA0
    const double cells = std::ceil(double(agentRadius_ / cellSize_));

    return (f32(cells) + 1.0f) * cellSize_;
}

Vec4 NavMesh::normal(u16 triangleIndex) const {
    // 0x429C60: B × A with A = v0 − v1, B = v2 − v1 (SHUFPS 0xC9 / 0xD2), then 0x40A230
    const Triangle& triangle = triangles_[triangleIndex];
    const Vec4& pivot = vertices_[triangle.v[1]].pos;
    const Vec4 edgeA = vertices_[triangle.v[0]].pos - pivot;
    const Vec4 edgeB = vertices_[triangle.v[2]].pos - pivot;

    return normalizeNewton(cross(edgeB, edgeA));
}

void NavMesh::place(const Gear::Mat4& owner) {
    if (vertices_.empty() || isMoving()) return;
    for (Vertex& vertex : vertices_) vertex.pos = Vec4::from(owner.transformPoint(vertex.pos.xyz()));
    for (Triangle& triangle : triangles_) triangle.centre = Vec4::from(owner.transformPoint(triangle.centre.xyz()));

    min_ = max_ = vertices_[0].pos;
    for (const Vertex& vertex : vertices_) {
        min_ = {std::min(min_.x, vertex.pos.x), std::min(min_.y, vertex.pos.y), std::min(min_.z, vertex.pos.z), 0};
        max_ = {std::max(max_.x, vertex.pos.x), std::max(max_.y, vertex.pos.y), std::max(max_.z, vertex.pos.z), 0};
    }
}

// Pilot::NavMesh's box query (vt+0x8C, 0x42DB60, the box shape the segment links ask for): the
// triangles of the mesh that meet an oriented box and that the request's area bytes let through.
// docs/formats/nav.md 3.7.
namespace {

f32 lane(const Vec4& vector, int i) {
    if (i == 0) return vector.x;
    if (i == 1) return vector.y;

    return vector.z;
}

// The box's axis-aligned bounds: the sum of its half extents' projections on each world axis
void boxBounds(const BoxQuery& query, Vec4* low, Vec4* high) {
    f32 lows[3];
    f32 highs[3];
    for (int i = 0; i < 3; i++) {
        const f32 extent = std::fabs(lane(query.axis[0], i)) * query.half.x +
                           std::fabs(lane(query.axis[1], i)) * query.half.y +
                           std::fabs(lane(query.axis[2], i)) * query.half.z;

        lows[i] = lane(query.centre, i) - extent;
        highs[i] = lane(query.centre, i) + extent;
    }

    *low = {lows[0], lows[1], lows[2], 0};
    *high = {highs[0], highs[1], highs[2], 0};
}

}  // namespace

bool NavMesh::meetsBox(const BoxQuery& query) const {
    // 0x424340: the mesh's kind shares a bit with the request's surface, its layer is the
    // request's, and the box's bounds meet the mesh's
    if (!(u32(kind_) & query.surface) || layer_ != query.layer) return false;
    Vec4 low;
    Vec4 high;
    boxBounds(query, &low, &high);
    const auto [meshLow, meshHigh] = worldBounds();

    return !(high.x < meshLow.x || low.x > meshHigh.x || high.y < meshLow.y || low.y > meshHigh.y ||
             high.z < meshLow.z || low.z > meshHigh.z);
}

void NavMesh::queryBox(const BoxQuery& query, std::vector<u32>* hits) const {
    // 0x42DB60. The triangles: not impassable (flag 8); an area-tested one (flag 0x10) whose area
    // type is within the patch type; its mask byte sharing a bit with the request's
    Vec4 low;
    Vec4 high;
    boxBounds(query, &low, &high);
    for (u32 i = 0; i < triangles_.size(); i++) {
        const Triangle& triangle = triangles_[i];
        if (triangle.flags & kFlagImpassable) continue;
        if ((triangle.flags & kFlagAreaTested) && u8(~query.patchType & (triangle.areaType ^ query.patchType)))
            continue;
        if (!(triangle.mask & query.areaMask)) continue;
        const Vec4& pointA = vertices_[triangle.v[0]].pos;
        const Vec4& pointB = vertices_[triangle.v[1]].pos;
        const Vec4& pointC = vertices_[triangle.v[2]].pos;
        Vec4 worldA = pointA;
        Vec4 worldB = pointB;
        Vec4 worldC = pointC;

        if (isMoving()) {  // [I] the exe moves the box into the mesh's frame instead
            worldA = toWorld(pointA);
            worldB = toWorld(pointB);
            worldC = toWorld(pointC);
        }

        // the triangle's bounds against the box's, then the box test
        const f32 minX = std::min({worldA.x, worldB.x, worldC.x});
        const f32 maxX = std::max({worldA.x, worldB.x, worldC.x});
        const f32 minY = std::min({worldA.y, worldB.y, worldC.y});
        const f32 maxY = std::max({worldA.y, worldB.y, worldC.y});
        const f32 minZ = std::min({worldA.z, worldB.z, worldC.z});
        const f32 maxZ = std::max({worldA.z, worldB.z, worldC.z});

        if (maxX < low.x || minX > high.x || maxY < low.y || minY > high.y || maxZ < low.z || minZ > high.z) continue;
        if (boxMeetsTriangle(query, worldA, worldB, worldC)) hits->push_back((u32(index_) << kMeshIndexShift) | i);
    }
}

// Pilot::NavMesh's locate (vt+0x84, 0x428110): a request's endpoint put on one navmesh. A ray from
// the endpoint along its direction (down) finds the triangle under it; failing that, with the near
// search allowed, the nearest triangle within the endpoint's radius gives the point of its edges
// nearest the endpoint, nudged toward its centre. docs/formats/nav.md 3.2.
namespace {

// 0x42C8B0: the endpoint made ready for one mesh. [I] Every loaded mesh is active (+4).
bool prepare(const NavMesh& mesh, PathEndpoint* endpoint) {
    if (!(endpoint->surface & u32(mesh.kind()))) return false;  // the mesh's kind (+0x11C) against the surface
    if (mesh.triangleCount() == 0) return false;                // vt+0x68

    // the ray starts Backlength back along its direction and reaches that much farther
    endpoint->pos = endpoint->pos - endpoint->dir * endpoint->backlength;
    endpoint->length = endpoint->backlength + endpoint->length;
    endpoint->backlength = 0;
    if (mesh.isMoving()) {
        endpoint->pos = mesh.toLocal(endpoint->pos);
        endpoint->dir = mesh.directionToLocal(endpoint->dir);
    }

    return true;
}

// 0x434500: the vertical ray against one triangle, a box test in XY first when the direction is
// straight up or down
bool rayVertical(const NavMesh& mesh, const Triangle& triangle, const PathEndpoint& endpoint, f32* t) {
    *t = 0;
    const Vec4& point0 = mesh.vertex(triangle.v[0]);
    const Vec4& point1 = mesh.vertex(triangle.v[1]);
    const Vec4& point2 = mesh.vertex(triangle.v[2]);

    if (!(kEps < std::fabs(std::fabs(endpoint.dir.z) - 1.0f))) {
        f32 minX = point0.x;
        f32 maxX = point0.x;
        f32 minY = point0.y;
        f32 maxY = point0.y;

        for (const Vec4* point : {&point1, &point2}) {
            if (!(point->x > minX)) minX = point->x;
            if (!(point->y > minY)) minY = point->y;
            if (!(maxX > point->x)) maxX = point->x;
            if (!(maxY > point->y)) maxY = point->y;
        }

        if (minX > endpoint.pos.x || endpoint.pos.x > maxX || minY > endpoint.pos.y || endpoint.pos.y > maxY)
            return false;
    }

    const Vec4 normal = normalizeNewton(cross(point2 - point1, point0 - point1));

    return rayTriangle(endpoint.pos, endpoint.dir, point0, point1, point2, normal, t,
                       endpoint.flags & kEndpointRejectBackface);
}

}  // namespace

bool NavMesh::passable(const Triangle& triangle, const PathEndpoint& endpoint) const {
    // the tests every locate makes (0x428CB6, 0x4295AE): not impassable, an area-tested triangle's
    // area within the endpoint's patch type, its mask byte sharing a bit with the endpoint's
    if (triangle.flags & kFlagImpassable) return false;
    if ((triangle.flags & kFlagAreaTested) && u8((triangle.areaType ^ endpoint.patchType) & ~endpoint.patchType))
        return false;

    return (triangle.mask & endpoint.areaType) != 0;
}

void NavMesh::gatherCandidates(const PathEndpoint& endpoint, std::vector<u16>* out) const {
    // 0x428970 → 0x44A2D0: the TrianglePartitioner's quadtree queried with a square of half-size
    // Radius around the point (the direction is vertical). [I] The quadtree (built after the load,
    // 0x42B590) isn't reproduced: the triangles whose XY bounds meet the square, in index order,
    // stand in for its nodes' lists. The ray only hits triangles over the point, which both hold;
    // their order decides only between hits within 1e-4 of each other.
    out->clear();
    const f32 radius = endpoint.radius;
    for (u32 i = 0; i < triangles_.size(); i++) {
        const Triangle& triangle = triangles_[i];
        const Vec4& pointA = vertices_[triangle.v[0]].pos;
        const Vec4& pointB = vertices_[triangle.v[1]].pos;
        const Vec4& pointC = vertices_[triangle.v[2]].pos;
        const f32 minX = std::fmin(pointA.x, std::fmin(pointB.x, pointC.x));
        const f32 maxX = std::fmax(pointA.x, std::fmax(pointB.x, pointC.x));
        const f32 minY = std::fmin(pointA.y, std::fmin(pointB.y, pointC.y));
        const f32 maxY = std::fmax(pointA.y, std::fmax(pointB.y, pointC.y));

        if (maxX < endpoint.pos.x - radius || minX > endpoint.pos.x + radius || maxY < endpoint.pos.y - radius ||
            minY > endpoint.pos.y + radius)
            continue;

        out->push_back(u16(i));
    }
}

bool NavMesh::hitTriangle(bool vertical, u16 triangleIndex, const PathEndpoint& endpoint, NavIndex* out) const {
    // 0x428C80
    const Triangle* candidate = triangle(triangleIndex);
    if (!passable(*candidate, endpoint)) return false;
    const u32 id = (u32(index_) << kMeshIndexShift) | triangleIndex;

    // 0x426690: the point is one of the triangle's vertices: taken as it is (its t isn't set)
    for (u32 vertexIndex : candidate->v) {
        if (vertices_[vertexIndex].pos == endpoint.pos) {
            out->tri = id;
            out->posLocal = endpoint.pos;
            return true;
        }
    }

    f32 t = 0;
    bool hit;
    if (vertical) {
        hit = rayVertical(*this, *candidate, endpoint, &t);
    } else {
        const Vec4& point0 = vertices_[candidate->v[0]].pos;
        const Vec4& point1 = vertices_[candidate->v[1]].pos;
        const Vec4& point2 = vertices_[candidate->v[2]].pos;
        const Vec4 normal = normalizeNewton(cross(point2 - point1, point0 - point1));

        hit = rayTriangle(endpoint.pos, endpoint.dir, point0, point1, point2, normal, &t,
                          endpoint.flags & kEndpointRejectBackface);
    }

    // the nearest along the ray within Length; a later one must be nearer by 1e-4 (0xD25064)
    if (hit && endpoint.length > t && out->t - kNearerHitMargin > t) {
        out->tri = id;
        out->t = t;
        return true;
    }

    return false;
}

bool NavMesh::locateHint(const PathEndpoint& endpoint, NavIndex* out, u32 tried[3]) const {
    // 0x428800: the hint's triangle of this mesh ([I] the exe takes the hint's low half as a
    // triangle of whichever mesh it locates on), then its three neighbours (0x428350, which the
    // full search then skips; HintTriSide 3, the default, tries every edge)
    const u16 hint = u16(endpoint.hint);
    const Triangle* hintTriangle = triangle(hint);
    if (!hintTriangle || !passable(*hintTriangle, endpoint)) return false;
    f32 t = 0;
    auto heightOk = [&](const Triangle& candidate) {
        return !(endpoint.minHeight - 0.0f >= kEps &&
                 std::fabs(endpoint.pos.z - candidate.centre.z) - endpoint.minHeight >= kEps);
    };

    if (rayVertical(*this, *hintTriangle, endpoint, &t) && heightOk(*hintTriangle)) {
        out->tri = (u32(index_) << kMeshIndexShift) | hint;
    } else {
        u32 found = kNoTriangle;
        for (u32 edge = 0; edge < kTriangleSides && found == kNoTriangle; edge++) {
            // [I] an edge flagged to another mesh (bit `edge` of +0x1A) goes through the manager's
            // mesh; no shipped triangle has one
            const u32 neighbourReference = hintTriangle->neighbour[edge];
            const Triangle* neighbourTriangle =
                neighbourReference == kNoTriangle ? nullptr : triangle(u16(neighbourReference));

            if (!neighbourTriangle) continue;
            tried[edge] = kNoTriangle;
            const bool areaOk = !(neighbourTriangle->flags & kFlagImpassable) &&
                                (((hintTriangle->flags & kFlagAreaTested) &&
                                  u8((hintTriangle->areaType ^ endpoint.patchType) & ~endpoint.patchType)) ||
                                 !(neighbourTriangle->flags & kFlagAreaTested) ||
                                 !u8((neighbourTriangle->areaType ^ endpoint.patchType) & ~endpoint.patchType));

            if (!areaOk || ((hintTriangle->mask & endpoint.areaType) && !(neighbourTriangle->mask & endpoint.areaType)))
                continue;

            tried[edge] = (u32(index_) << kMeshIndexShift) | u16(neighbourReference);
            if (rayVertical(*this, *neighbourTriangle, endpoint, &t) &&
                (endpoint.minHeight <= 0 ||
                 std::fabs(endpoint.pos.z - neighbourTriangle->centre.z) <= endpoint.minHeight))
                found = (u32(index_) << kMeshIndexShift) | u16(neighbourReference);
        }

        if (found == kNoTriangle) return false;
        out->tri = found;
    }

    out->posLocal = endpoint.dir * t + endpoint.pos;
    out->t = t;

    return true;
}

bool NavMesh::locateVertical(const PathEndpoint& endpoint, NavIndex* out, std::vector<u16>* candidates) const {
    // 0x4286F0
    out->posLocal = {};
    out->tri = kNoTriangle;
    out->t = kFltMax;
    u32 tried[3] = {kNoTriangle, kNoTriangle, kNoTriangle};  // the hint's neighbours the walk tested
    if (endpoint.hint != kNoTriangle && locateHint(endpoint, out, tried)) return true;

    // 0x428AF0: the candidates, each tested but the hint and its neighbours already tried
    const bool vertical = std::fabs(endpoint.dir.z) > kVerticalCosine;  // within 5° of vertical
    gatherCandidates(endpoint, candidates);
    for (u16 candidate : *candidates) {
        const u32 id = (u32(index_) << kMeshIndexShift) | candidate;
        if (id == endpoint.hint || id == tried[0] || id == tried[1] || id == tried[2]) continue;
        hitTriangle(vertical, candidate, endpoint, out);
    }

    if (out->tri == kNoTriangle) return false;
    if (endpoint.minHeight > 0.0f) {
        const Triangle* found = triangle(u16(out->tri));
        if (std::fabs(endpoint.pos.z - found->centre.z) > endpoint.minHeight) {
            out->tri = kNoTriangle;
            return false;
        }
    }

    out->posLocal = endpoint.dir * out->t + endpoint.pos;

    return true;
}

bool NavMesh::locateNearest(const PathEndpoint& endpoint, NavIndex* out, const std::vector<u16>* candidates) const {
    // 0x429260
    if (!(endpoint.surface & u32(kind_))) return false;
    out->posLocal = {};

    // 0x429540 over the vertical search's candidates, or, without them, 0x429700 / 0x4297D0 /
    // 0x429910 over the quadtree's cells around the point within Radius. [I] Both take the
    // triangles whose XY bounds meet the square of half-size Radius (gatherCandidates)
    std::vector<u16> own;
    if (!candidates) {
        gatherCandidates(endpoint, &own);
        candidates = &own;
    }

    f32 best = kFltMax;
    u32 bestTriangle = kNoBestTriangle;
    for (u16 candidate : *candidates) {
        const Triangle& triangle = triangles_[candidate];
        if (!passable(triangle, endpoint)) continue;
        if (endpoint.minHeight > 0.0f) {
            bool above = false;
            for (u32 vertexIndex : triangle.v)
                if (endpoint.pos.z > vertices_[vertexIndex].pos.z + endpoint.minHeight) above = true;

            if (!above) continue;
        }

        const f32 distance = triangleDistanceSq(endpoint.pos, vertices_[triangle.v[0]].pos,
                                                vertices_[triangle.v[1]].pos, vertices_[triangle.v[2]].pos, false);
        if (distance != -kFltMax && best > distance) {
            best = distance;
            bestTriangle = candidate;
        }
    }

    if (bestTriangle == kNoBestTriangle) return false;

    // 0x429470: the point of the triangle's edges nearest the endpoint (0x434450), moved toward the
    // centre by half the way or 0.02 m, whichever is less
    const Triangle& nearest = triangles_[bestTriangle];
    Vec4 closest;
    f32 closestDistance = kFltMax;

    for (u32 i = 0; i < kTriangleSides; i++) {
        Vec4 edgePoint;
        const f32 edgeDistance = closestOnSegment(endpoint.pos, vertices_[nearest.v[i]].pos,
                                                  vertices_[nearest.v[(i + 1) % kTriangleSides]].pos, &edgePoint);

        if (closestDistance > edgeDistance) {
            closestDistance = edgeDistance;
            closest = edgePoint;
        }
    }

    const Vec4 toCentre = nearest.centre - closest;
    const f32 toCentreLength = length(toCentre);
    const Vec4 direction{toCentre.x / toCentreLength, toCentre.y / toCentreLength, toCentre.z / toCentreLength,
                         toCentre.w / toCentreLength};
    const f32 half = toCentreLength * 0.5f;
    const f32 step = half > kNearStepLimit ? kNearStepLimit : half;

    out->posLocal = direction * step + closest;

    // within Radius of the endpoint's segment (Backlength behind, Length ahead)
    if (!(kEps > endpoint.radius - 0.0f)) {
        const Vec4 segmentStart = endpoint.pos - endpoint.dir * endpoint.backlength;
        const Vec4 segmentEnd = endpoint.dir * endpoint.length + endpoint.pos;
        if (segmentDistanceSq(out->posLocal, segmentStart, segmentEnd) > endpoint.radius * endpoint.radius)
            return false;
    }

    out->tri = (u32(index_) << kMeshIndexShift) | bestTriangle;

    return true;
}

bool NavMesh::locate(const PathEndpoint& endpoint, NavIndex* out, bool allowNear) const {
    // 0x428110
    PathEndpoint prepared = endpoint;
    if (!prepare(*this, &prepared)) return false;
    std::vector<u16> candidates;
    bool found = false;
    if (locateVertical(prepared, out, &candidates)) {
        out->inside = true;
        found = true;
    } else if (allowNear && locateNearest(prepared, out, &candidates)) {
        found = true;  // +0x34 left as the caller had it
    }

    if (found) out->pos = toWorld(out->posLocal);

    return found;
}

bool NavMesh::locateNear(const PathEndpoint& endpoint, NavIndex* out) const {
    // 0x4282A0
    PathEndpoint prepared = endpoint;
    if (!prepare(*this, &prepared) || !locateNearest(prepared, out, nullptr)) return false;
    out->pos = toWorld(out->posLocal);

    return true;
}

}  // namespace LyN::Pilot
