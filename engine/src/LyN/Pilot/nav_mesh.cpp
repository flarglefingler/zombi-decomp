#include "Pilot/NavMesh.h"

#include <algorithm>
#include <cmath>

#include "Gear/Logging/Log.h"
#include "Pilot/NavMeshManager.h"
#include "Resource/ResourceContainer.h"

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

}  // namespace LyN::Pilot
