#include "Pilot/NavMesh.h"

#include <algorithm>
#include <cmath>

#include "Gear/Logging/Log.h"
#include "Pilot/NavMeshManager.h"
#include "Resource/ResourceContainer.h"
#include "Pilot/EdgeLinkBuilder.h"
#include "Pilot/Geometry.h"

// NavMesh (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   nav_mesh.cpp, nav_mesh_query.cpp, NavMeshLocate.cpp   (no class of its own)

namespace LyN::Pilot {

namespace {

// The Pilot stream adapter's reads (vtable 0xD1C758): little-endian, bools as u32 (0xBC62F0).
u64 readU64(LyN::Resource::Reader& r) {
    const u64 lo = r.readU32();
    return lo | (u64(r.readU32()) << 32);
}

bool readBool(LyN::Resource::Reader& r) { return r.readU32() != 0; }
Vec4 readVec3(LyN::Resource::Reader& r) {
    Vec4 v;
    v.x = r.readF32();
    v.y = r.readF32();
    v.z = r.readF32();

    return v;
}

// 0x4066A0: u16 triangle, u64 mesh id; kept as (mesh index << 16) | triangle
u32 readTriRef(LyN::Resource::Reader& r, u64 ownId, u16 ownIndex, NavMeshManager& manager) {
    const u16 tri = r.readU16();
    const u64 mesh = readU64(r);
    if (tri == 0xFFFF || mesh == ~u64(0)) return kNoTriangle;

    // [I] a reference to another mesh is resolved by the manager's index of that id (none in the
    // shipped data, which has no cross-mesh neighbours: docs/formats/nav.md 2.1)
    const u16 index = mesh == ownId ? ownIndex : manager.indexFor(mesh);
    return (u32(index) << 16) | tri;
}

// 0x401620: one side of a Pilot navlink extremity (none in the shipped data)
void skipSide(LyN::Resource::Reader& r) {
    r.skip(24);           // two vec3
    r.skip(4 * 4 + 4);    // Surface, Backlength, Length, Radius, InactiveMesh
    r.skip(2 + 8);        // HintNavIndex
    r.skip(1 + 8 + 4 + 1 + 1 + 4 + 4 + 1);  // Layer .. HintTriSide
}

// 0x437710: a Pilot navlink (none in the shipped data)
void skipPilotNavLink(LyN::Resource::Reader& r) {
    r.skip(8 + 8 + 4 + 8 + 4 + 1 + 1);
    for (int i = 0; i < 2; i++) {
        r.skip(2 + 8);  // ref
        r.skip(24);     // vec3, vec3
        skipSide(r);
        skipSide(r);
    }

    r.skip(4 + 4 + 8 + 1);
}

}  // namespace

std::unique_ptr<NavMesh> NavMesh::load(LyN::Resource::Reader& r, NavMeshManager& manager) {
    auto mesh = std::make_unique<NavMesh>();
    NavMesh& m = *mesh;
    m.version_ = r.readU32();  // +0x20C
    if (m.version_ < 0x82)
        throw Gear::LoadError(
            "Attempting to load navmesh version that is no longer supported, navmesh needs rebuilding.");
    m.id_ = readU64(r);  // +0xB8
    if (manager.mesh(m.id_))
        throw Gear::LoadError(
            Gear::format("Try to load a NavMesh with an already registered MeshID. You have to destroy "
                         "the NavMesh 0x%016llX before loading a new one with the same MeshID",
                         (unsigned long long)m.id_));
    if (r.readU32() != 1) throw Gear::LoadError("Attempting to load navmesh saved with a different areatype size.");
    const u16 index = manager.indexFor(m.id_);  // +0xB0 = vt+0x30(id)
    m.index_ = index;
    for (u32 n = r.readU32(); n; n--) r.skip(8);  // +0xE0 [empty in the data]
    if (r.readU32() != 0xFFFFFFFF) {              // the tile set (0x4333F0) and the tile [none]
        r.skip(4 + 4 + 12 + 4);
        r.skip(4 + 4);
    }

    // the multistate (0x427D90) [none]
    const u16 msId = r.readU16(), msStage = r.readU16();
    if (msId && msStage != 0xFFFF)
        for (u32 n = r.readU32(); n; n--) r.skip(4);
    for (u32 n = r.readU32(); n; n--) {  // MultiStateStitchBorders [none]
        r.skip(2);
        for (u32 k = r.readU32(); k; k--) r.skip(24);
    }

    // the geometry (+0x10, 0x43C320): vertices (0x450BE0: x, y, z, then w 0; the valence's 7 bits)
    m.vertices_.resize(r.readU32());
    for (Vertex& v : m.vertices_) {
        v.pos = readVec3(r);
        v.valence = r.readU32() & 0x7F;
    }

    for (u32 n = r.readU32(); n; n--) r.skip(4);  // [empty]

    // the triangles (+0x14, 0x4342D0)
    m.triangles_.resize(r.readU32());
    for (Triangle& t : m.triangles_) {
        for (u32& v : t.v) v = r.readU32();
        for (u32& n : t.neighbour) n = readTriRef(r, m.id_, index, manager);
        for (int i = 0; i < 3; i++)
            if (readBool(r)) t.flags |= u8(1u << i);
        t.centre = readVec3(r);
        t.areaType = r.readU8();
        t.mask = r.readU8();
    }

    for (u32 n = r.readU32(); n; n--) skipPilotNavLink(r);  // GlobalNavLinksManager (0x41BF60) [none]
    for (u32 n = r.readU32(); n; n--) r.skip(2);           // +0x1E0 [empty]
    for (u32 n = r.readU32(); n; n--) {                      // 0x448680 [empty]
        r.skip(2);
        for (u32 k = r.readU32(); k; k--) r.skip(4);
    }

    m.actorId_ = i32(r.readU32());  // +0x114
    m.kind_ = i32(r.readU32());     // +0x11C
    for (f32& f : m.matrix_) f = r.readF32();  // +0x120, column by column (0x427A20)
    if (m.version_ >= 0x83) m.word118_ = r.readU32();  // +0x118
    if (m.version_ < 0x84) throw Gear::LoadError(".nav: a Pilot navmesh below 0x84 (0x430F90) isn't read");
    for (u32 n = r.readU32(); n; n--) r.skip(2);  // +0xF0 (0x430F30) [empty]
    for (u32 n = r.readU32(); n; n--) {             // edge records (+0x54, 0x404780) [none]
        if (m.version_ >= 0x85)
            r.skip(10 + 1 + 4 + 4);
        else
            r.skip(4 + 4 + 12 + 12 + 10 + 1);
        r.skip(10 + 10 + 4 + 4 + 8 + 4);
    }

    m.agentRadius_ = r.readF32();  // +0x1E8
    m.agentHeight_ = r.readF32();
    m.cellSize_ = r.readF32();
    m.cellHeight_ = r.readF32();
    readBool(r);                   // +0x1E4
    m.layer_ = r.readU8();         // +0x1F8
    readBool(r);                   // +7
    readBool(r);                   // +8

    if (!m.vertices_.empty()) {
        m.min_ = m.max_ = m.vertices_[0].pos;
        for (const Vertex& v : m.vertices_) {
            m.min_ = {std::min(m.min_.x, v.pos.x), std::min(m.min_.y, v.pos.y), std::min(m.min_.z, v.pos.z), 0};
            m.max_ = {std::max(m.max_.x, v.pos.x), std::max(m.max_.y, v.pos.y), std::max(m.max_.z, v.pos.z), 0};
        }
    }

    return mesh;
}

f32 NavMesh::erosion() const {
    // 0x426AA0
    const double cells = std::ceil(double(agentRadius_ / cellSize_));
    return (f32(cells) + 1.0f) * cellSize_;
}

Vec4 NavMesh::normal(u16 tri) const {
    // 0x429C60: B × A with A = v0 − v1, B = v2 − v1 (SHUFPS 0xC9 / 0xD2), then 0x40A230
    const Triangle& t = triangles_[tri];
    const Vec4& p1 = vertices_[t.v[1]].pos;
    const Vec4 a = vertices_[t.v[0]].pos - p1;
    const Vec4 b = vertices_[t.v[2]].pos - p1;

    return normalizeNewton(cross(b, a));
}

void NavMesh::place(const Gear::Mat4& owner) {
    if (vertices_.empty() || isMoving()) return;
    for (Vertex& v : vertices_) v.pos = Vec4::from(owner.transformPoint(v.pos.xyz()));
    for (Triangle& t : triangles_) t.centre = Vec4::from(owner.transformPoint(t.centre.xyz()));
    min_ = max_ = vertices_[0].pos;
    for (const Vertex& v : vertices_) {
        min_ = {std::min(min_.x, v.pos.x), std::min(min_.y, v.pos.y), std::min(min_.z, v.pos.z), 0};
        max_ = {std::max(max_.x, v.pos.x), std::max(max_.y, v.pos.y), std::max(max_.z, v.pos.z), 0};
    }
}

// Pilot::NavMesh's box query (vt+0x8C, 0x42DB60, the box shape the segment links ask for): the
// triangles of the mesh that meet an oriented box and that the request's area bytes let through.
// docs/formats/nav.md 3.7.
namespace {

f32 lane(const Vec4& v, int i) { return i == 0 ? v.x : i == 1 ? v.y : v.z; }

// The box's axis-aligned bounds: the sum of its half extents' projections on each world axis
void boxBounds(const BoxQuery& q, Vec4* lo, Vec4* hi) {
    f32 mn[3], mx[3];
    for (int i = 0; i < 3; i++) {
        const f32 ext = std::fabs(lane(q.axis[0], i)) * q.half.x + std::fabs(lane(q.axis[1], i)) * q.half.y +
                        std::fabs(lane(q.axis[2], i)) * q.half.z;
        mn[i] = lane(q.centre, i) - ext;
        mx[i] = lane(q.centre, i) + ext;
    }

    *lo = {mn[0], mn[1], mn[2], 0};
    *hi = {mx[0], mx[1], mx[2], 0};
}

}  // namespace

bool NavMesh::meetsBox(const BoxQuery& q) const {
    // 0x424340: the mesh's kind shares a bit with the request's surface, its layer is the
    // request's, and the box's bounds meet the mesh's
    if (!(u32(kind_) & q.surface) || layer_ != q.layer) return false;
    Vec4 lo, hi;
    boxBounds(q, &lo, &hi);
    const auto [mlo, mhi] = worldBounds();

    return !(hi.x < mlo.x || lo.x > mhi.x || hi.y < mlo.y || lo.y > mhi.y || hi.z < mlo.z || lo.z > mhi.z);
}

void NavMesh::queryBox(const BoxQuery& q, std::vector<u32>* hits) const {
    // 0x42DB60. The triangles: not impassable (flag 8); an area-tested one (flag 0x10) whose area
    // type is within the patch type; its mask byte sharing a bit with the request's
    Vec4 lo, hi;
    boxBounds(q, &lo, &hi);
    for (u32 i = 0; i < triangles_.size(); i++) {
        const Triangle& t = triangles_[i];
        if (t.flags & 8) continue;
        if ((t.flags & 0x10) && u8(~q.patchType & (t.areaType ^ q.patchType))) continue;
        if (!(t.mask & q.areaMask)) continue;
        const Vec4& a = vertices_[t.v[0]].pos;
        const Vec4& b = vertices_[t.v[1]].pos;
        const Vec4& c = vertices_[t.v[2]].pos;
        Vec4 va = a, vb = b, vc = c;

        if (isMoving()) {  // [I] the exe moves the box into the mesh's frame instead
            va = toWorld(a);
            vb = toWorld(b);
            vc = toWorld(c);
        }

        // the triangle's bounds against the box's, then the box test
        const f32 minX = std::min({va.x, vb.x, vc.x}), maxX = std::max({va.x, vb.x, vc.x});
        const f32 minY = std::min({va.y, vb.y, vc.y}), maxY = std::max({va.y, vb.y, vc.y});
        const f32 minZ = std::min({va.z, vb.z, vc.z}), maxZ = std::max({va.z, vb.z, vc.z});

        if (maxX < lo.x || minX > hi.x || maxY < lo.y || minY > hi.y || maxZ < lo.z || minZ > hi.z) continue;
        if (boxMeetsTriangle(q, va, vb, vc)) hits->push_back((u32(index_) << 16) | i);
    }
}

// Pilot::NavMesh's locate (vt+0x84, 0x428110): a request's endpoint put on one navmesh. A ray from
// the endpoint along its direction (down) finds the triangle under it; failing that, with the near
// search allowed, the nearest triangle within the endpoint's radius gives the point of its edges
// nearest the endpoint, nudged toward its centre. docs/formats/nav.md 3.2.
namespace {

constexpr f32 kFltMax = 3.40282347e+38f;
constexpr f32 kEps = 9.99999997e-07f;  // 0xD25058

// 0x42C8B0: the endpoint made ready for one mesh. [I] Every loaded mesh is active (+4).
bool prepare(const NavMesh& mesh, PathEndpoint* e) {
    if (!(e->surface & u32(mesh.kind()))) return false;  // the mesh's kind (+0x11C) against the surface
    if (mesh.triangleCount() == 0) return false;        // vt+0x68

    // the ray starts Backlength back along its direction and reaches that much farther
    e->pos = e->pos - e->dir * e->backlength;
    e->length = e->backlength + e->length;
    e->backlength = 0;
    if (mesh.isMoving()) {
        e->pos = mesh.toLocal(e->pos);
        e->dir = mesh.directionToLocal(e->dir);
    }

    return true;
}

// 0x434500: the vertical ray against one triangle, a box test in XY first when the direction is
// straight up or down
bool rayVertical(const NavMesh& mesh, const Triangle& tri, const PathEndpoint& e, f32* t) {
    *t = 0;
    const Vec4& p0 = mesh.vertex(tri.v[0]);
    const Vec4& p1 = mesh.vertex(tri.v[1]);
    const Vec4& p2 = mesh.vertex(tri.v[2]);

    if (!(kEps < std::fabs(std::fabs(e.dir.z) - 1.0f))) {
        f32 minX = p0.x, maxX = p0.x, minY = p0.y, maxY = p0.y;
        for (const Vec4* v : {&p1, &p2}) {
            if (!(v->x > minX)) minX = v->x;
            if (!(v->y > minY)) minY = v->y;
            if (!(maxX > v->x)) maxX = v->x;
            if (!(maxY > v->y)) maxY = v->y;
        }

        if (minX > e.pos.x || e.pos.x > maxX || minY > e.pos.y || e.pos.y > maxY) return false;
    }

    const Vec4 n = normalizeNewton(cross(p2 - p1, p0 - p1));
    return rayTriangle(e.pos, e.dir, p0, p1, p2, n, t, e.flags & 1);
}

}  // namespace

bool NavMesh::passable(const Triangle& t, const PathEndpoint& e) const {
    // the tests every locate makes (0x428CB6, 0x4295AE): not impassable, an area-tested triangle's
    // area within the endpoint's patch type, its mask byte sharing a bit with the endpoint's
    if (t.flags & 8) return false;
    if ((t.flags & 0x10) && u8((t.areaType ^ e.patchType) & ~e.patchType)) return false;

    return (t.mask & e.areaType) != 0;
}

void NavMesh::gatherCandidates(const PathEndpoint& e, std::vector<u16>* out) const {
    // 0x428970 → 0x44A2D0: the TrianglePartitioner's quadtree queried with a square of half-size
    // Radius around the point (the direction is vertical). [I] The quadtree (built after the load,
    // 0x42B590) isn't reproduced: the triangles whose XY bounds meet the square, in index order,
    // stand in for its nodes' lists. The ray only hits triangles over the point, which both hold;
    // their order decides only between hits within 1e-4 of each other.
    out->clear();
    const f32 r = e.radius;
    for (u32 i = 0; i < triangles_.size(); i++) {
        const Triangle& t = triangles_[i];
        const Vec4& a = vertices_[t.v[0]].pos;
        const Vec4& b = vertices_[t.v[1]].pos;
        const Vec4& c = vertices_[t.v[2]].pos;
        const f32 minX = std::fmin(a.x, std::fmin(b.x, c.x)), maxX = std::fmax(a.x, std::fmax(b.x, c.x));
        const f32 minY = std::fmin(a.y, std::fmin(b.y, c.y)), maxY = std::fmax(a.y, std::fmax(b.y, c.y));

        if (maxX < e.pos.x - r || minX > e.pos.x + r || maxY < e.pos.y - r || minY > e.pos.y + r) continue;
        out->push_back(u16(i));
    }
}

bool NavMesh::hitTriangle(bool vertical, u16 index, const PathEndpoint& e, NavIndex* out) const {
    // 0x428C80
    const Triangle* tri = triangle(index);
    if (!passable(*tri, e)) return false;
    const u32 id = (u32(index_) << 16) | index;

    // 0x426690: the point is one of the triangle's vertices: taken as it is (its t isn't set)
    for (u32 v : tri->v) {
        if (vertices_[v].pos == e.pos) {
            out->tri = id;
            out->posLocal = e.pos;
            return true;
        }
    }

    f32 t = 0;
    bool hit;
    if (vertical) {
        hit = rayVertical(*this, *tri, e, &t);
    } else {
        const Vec4& p0 = vertices_[tri->v[0]].pos;
        const Vec4& p1 = vertices_[tri->v[1]].pos;
        const Vec4& p2 = vertices_[tri->v[2]].pos;
        const Vec4 n = normalizeNewton(cross(p2 - p1, p0 - p1));

        hit = rayTriangle(e.pos, e.dir, p0, p1, p2, n, &t, e.flags & 1);
    }

    // the nearest along the ray within Length; a later one must be nearer by 1e-4 (0xD25064)
    if (hit && e.length > t && out->t - 9.99999975e-05f > t) {
        out->tri = id;
        out->t = t;
        return true;
    }

    return false;
}

bool NavMesh::locateHint(const PathEndpoint& e, NavIndex* out, u32 tried[3]) const {
    // 0x428800: the hint's triangle of this mesh ([I] the exe takes the hint's low half as a
    // triangle of whichever mesh it locates on), then its three neighbours (0x428350, which the
    // full search then skips; HintTriSide 3, the default, tries every edge)
    const u16 hint = u16(e.hint);
    const Triangle* tri = triangle(hint);
    if (!tri || !passable(*tri, e)) return false;
    f32 t = 0;
    auto heightOk = [&](const Triangle& h) {
        return !(e.minHeight - 0.0f >= kEps && std::fabs(e.pos.z - h.centre.z) - e.minHeight >= kEps);
    };

    if (rayVertical(*this, *tri, e, &t) && heightOk(*tri)) {
        out->tri = (u32(index_) << 16) | hint;
    } else {
        u32 found = kNoTriangle;
        for (u32 edge = 0; edge < 3 && found == kNoTriangle; edge++) {
            // [I] an edge flagged to another mesh (bit `edge` of +0x1A) goes through the manager's
            // mesh; no shipped triangle has one
            const u32 nb = tri->neighbour[edge];
            const Triangle* n = nb == kNoTriangle ? nullptr : triangle(u16(nb));
            if (!n) continue;
            tried[edge] = kNoTriangle;
            const bool areaOk =
                !(n->flags & 8) && (((tri->flags & 0x10) && u8((tri->areaType ^ e.patchType) & ~e.patchType)) ||
                                    !(n->flags & 0x10) || !u8((n->areaType ^ e.patchType) & ~e.patchType));

            if (!areaOk || ((tri->mask & e.areaType) && !(n->mask & e.areaType))) continue;
            tried[edge] = (u32(index_) << 16) | u16(nb);
            if (rayVertical(*this, *n, e, &t) && (e.minHeight <= 0 || std::fabs(e.pos.z - n->centre.z) <= e.minHeight))
                found = (u32(index_) << 16) | u16(nb);
        }

        if (found == kNoTriangle) return false;
        out->tri = found;
    }

    out->posLocal = e.dir * t + e.pos;
    out->t = t;
    return true;
}

bool NavMesh::locateVertical(const PathEndpoint& e, NavIndex* out, std::vector<u16>* candidates) const {
    // 0x4286F0
    out->posLocal = {};
    out->tri = kNoTriangle;
    out->t = kFltMax;
    u32 tried[3] = {kNoTriangle, kNoTriangle, kNoTriangle};  // the hint's neighbours the walk tested
    if (e.hint != kNoTriangle && locateHint(e, out, tried)) return true;

    // 0x428AF0: the candidates, each tested but the hint and its neighbours already tried
    const bool vertical = std::fabs(e.dir.z) > 0.9961947f;  // within 5° of vertical
    gatherCandidates(e, candidates);
    for (u16 c : *candidates) {
        const u32 id = (u32(index_) << 16) | c;
        if (id == e.hint || id == tried[0] || id == tried[1] || id == tried[2]) continue;
        hitTriangle(vertical, c, e, out);
    }

    if (out->tri == kNoTriangle) return false;
    if (e.minHeight > 0.0f) {
        const Triangle* t = triangle(u16(out->tri));
        if (std::fabs(e.pos.z - t->centre.z) > e.minHeight) {
            out->tri = kNoTriangle;
            return false;
        }
    }

    out->posLocal = e.dir * out->t + e.pos;
    return true;
}

bool NavMesh::locateNearest(const PathEndpoint& e, NavIndex* out, const std::vector<u16>* candidates) const {
    // 0x429260
    if (!(e.surface & u32(kind_))) return false;
    out->posLocal = {};

    // 0x429540 over the vertical search's candidates, or, without them, 0x429700 / 0x4297D0 /
    // 0x429910 over the quadtree's cells around the point within Radius. [I] Both take the
    // triangles whose XY bounds meet the square of half-size Radius (gatherCandidates)
    std::vector<u16> own;
    if (!candidates) {
        gatherCandidates(e, &own);
        candidates = &own;
    }

    f32 best = kFltMax;
    u32 bestTri = 0xFFFF;
    for (u16 c : *candidates) {
        const Triangle& t = triangles_[c];
        if (!passable(t, e)) continue;
        if (e.minHeight > 0.0f) {
            bool above = false;
            for (u32 v : t.v)
                if (e.pos.z > vertices_[v].pos.z + e.minHeight) above = true;
            if (!above) continue;
        }

        const f32 d = triangleDistanceSq(e.pos, vertices_[t.v[0]].pos, vertices_[t.v[1]].pos, vertices_[t.v[2]].pos);
        if (d != -kFltMax && best > d) {
            best = d;
            bestTri = c;
        }
    }

    if (bestTri == 0xFFFF) return false;

    // 0x429470: the point of the triangle's edges nearest the endpoint (0x434450), moved toward the
    // centre by half the way or 0.02 m, whichever is less
    const Triangle& t = triangles_[bestTri];
    Vec4 cp;
    f32 d = kFltMax;

    for (u32 i = 0; i < 3; i++) {
        Vec4 q;
        const f32 di = closestOnSegment(e.pos, vertices_[t.v[i]].pos, vertices_[t.v[(i + 1) % 3]].pos, &q);
        if (d > di) {
            d = di;
            cp = q;
        }
    }

    const Vec4 toCentre = t.centre - cp;
    const f32 len = length(toCentre);
    const Vec4 dir{toCentre.x / len, toCentre.y / len, toCentre.z / len, toCentre.w / len};
    const f32 half = len * 0.5f;
    const f32 step = half > 0.0199999996f ? 0.0199999996f : half;

    out->posLocal = dir * step + cp;

    // within Radius of the endpoint's segment (Backlength behind, Length ahead)
    if (!(kEps > e.radius - 0.0f)) {
        const Vec4 a = e.pos - e.dir * e.backlength;
        const Vec4 b = e.dir * e.length + e.pos;
        if (segmentDistanceSq(out->posLocal, a, b) > e.radius * e.radius) return false;
    }

    out->tri = (u32(index_) << 16) | bestTri;
    return true;
}

bool NavMesh::locate(const PathEndpoint& endpoint, NavIndex* out, bool allowNear) const {
    // 0x428110
    PathEndpoint e = endpoint;
    if (!prepare(*this, &e)) return false;
    std::vector<u16> candidates;
    bool found = false;
    if (locateVertical(e, out, &candidates)) {
        out->inside = true;
        found = true;
    } else if (allowNear && locateNearest(e, out, &candidates)) {
        found = true;  // +0x34 left as the caller had it
    }

    if (found) out->pos = toWorld(out->posLocal);
    return found;
}

bool NavMesh::locateNear(const PathEndpoint& endpoint, NavIndex* out) const {
    // 0x4282A0
    PathEndpoint e = endpoint;
    if (!prepare(*this, &e) || !locateNearest(e, out, nullptr)) return false;
    out->pos = toWorld(out->posLocal);

    return true;
}

}  // namespace LyN::Pilot
