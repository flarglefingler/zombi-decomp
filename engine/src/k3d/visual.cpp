#include "k3d/visual.h"

#include <algorithm>
#include <limits>
#include <unordered_map>

namespace k3d {
namespace {

constexpr u32 kMeshMagic = 0xC0DEC0DE;
constexpr u32 kMinMeshVersion = 0x2D;

std::vector<core::Vec3> readVec3s(res::Reader& r, u32 n) {
    std::vector<core::Vec3> v(n);
    for (auto& p : v) p = {r.readF32(), r.readF32(), r.readF32()};
    return v;
}

std::vector<core::Vec2> readVec2s(res::Reader& r, u32 n) {
    std::vector<core::Vec2> v(n);
    for (auto& p : v) p = {r.readF32(), r.readF32()};
    return v;
}

// zd_K3D_geometric_Load (0x528190), versions >= 45 (shipped data is 47).
void readGeometric(res::Reader& r, GeometricMesh& m) {
    if (r.readU32() != kMeshMagic) throw core::LoadError("mesh without 0xC0DEC0DE marker (old format)");
    m.version = r.readU32();
    if (m.version < kMinMeshVersion) throw core::LoadError(core::format("mesh version %u not supported", m.version));

    u32 nPoints = r.readU32();
    u32 nNormals = r.readU32();
    u32 nTangents = r.readU32();
    u32 nBinormals = r.readU32();
    u32 nColors = r.readU32();
    u32 nUv1 = r.readU32();
    u32 nUv2 = r.readU32();
    u32 nElements = r.readU32();
    u32 nStreams = r.readU32();
    m.flags = r.readU32();

    m.points = readVec3s(r, nPoints);
    m.normals = readVec3s(r, nNormals);
    m.tangents = readVec3s(r, nTangents);
    m.binormals = readVec3s(r, nBinormals);
    m.colors.resize(nColors);
    for (u32& c : m.colors) c = r.readU32();
    m.uv1 = readVec2s(r, nUv1);
    m.uv2 = readVec2s(r, nUv2);

    m.elements.resize(nElements);
    for (Element& e : m.elements) {
        e.materialId = r.readU16();
        e.field16 = r.readU16();
        e.flags = r.readU16();
        u32 nTris = r.readU32();
        if (m.version > 0x2A) e.name = r.readString();
        e.triangles.resize(nTris);
        for (Triangle& t : e.triangles) {
            u16* dst[5] = {t.point, t.uv, t.normal, t.tangent, t.binormal};
            for (u16* d : dst) {
                for (int i = 0; i < 3; i++) d[i] = r.readU16();
            }
        }
        r.skip(size_t(nTris) * 0x12);  // colour indices + more, skipped by the engine on PC
        if (m.flags & 0x4000) r.skip(size_t(nTris) * 12);
        if (e.flags & 0x80) r.skip(nTris);
        if (e.flags & 0x20) r.skip(size_t(nTris) * 6);
    }

    // zd_K3D_geometric_LoadStream (0x5250F0)
    for (u32 i = 0; i < nStreams; i++) {
        VertexStream s;
        if (r.readU32() != 0) s.type = r.readU32();
        r.skip(0x20);
        s.values.resize(nPoints);
        for (u32& v : s.values) v = r.readU32();
        r.skip(8);
        m.streams.push_back(std::move(s));
    }
    // GPU buffers and more follow; not parsed yet.
}

}  // namespace

Visual parseVisual(const res::Resource& resource) {
    resource.expectTag("VISU");
    res::Reader r(resource.data());
    Visual v;
    u32 type = r.readU32();
    if (type == u32(VisualType::Lod)) {
        v.type = VisualType::Lod;
        for (const res::Ref& ref : resource.refs()) v.lodKeys.push_back(ref.key);
        return v;
    }
    if (type != u32(VisualType::Mesh)) throw core::LoadError(core::format("visual type %u not supported", type));
    v.mesh.visFlags = r.readU16();
    r.skip(0x28);  // bounding volume
    readGeometric(r, v.mesh);
    return v;
}

RenderMesh buildRenderMesh(const GeometricMesh& m) {
    RenderMesh out;
    constexpr f32 inf = std::numeric_limits<f32>::infinity();
    out.boundsMin = {inf, inf, inf};
    out.boundsMax = {-inf, -inf, -inf};

    for (const Element& e : m.elements) {
        std::unordered_map<u64, u32> remap;
        MeshPart part;
        part.firstIndex = u32(out.indices.size());
        part.materialId = e.materialId;
        for (const Triangle& t : e.triangles) {
            for (int c = 0; c < 3; c++) {
                u16 p = t.point[c];
                u16 uv = m.uv1.empty() ? 0 : t.uv[c];
                u16 n = m.normals.empty() ? 0 : t.normal[c];
                if (p >= m.points.size() || (!m.uv1.empty() && uv >= m.uv1.size()) ||
                    (!m.normals.empty() && n >= m.normals.size())) {
                    throw core::LoadError("triangle index out of range");
                }
                u64 key = u64(p) | (u64(uv) << 16) | (u64(n) << 32);
                auto [it, inserted] = remap.try_emplace(key, u32(out.vertices.size()));
                if (inserted) {
                    Vertex v{};
                    core::Vec3 pos = m.points[p];
                    v.position[0] = pos.x; v.position[1] = pos.y; v.position[2] = pos.z;
                    core::Vec3 nrm = m.normals.empty() ? core::Vec3{0, 0, 1} : m.normals[n];
                    v.normal[0] = nrm.x; v.normal[1] = nrm.y; v.normal[2] = nrm.z;
                    if (!m.uv1.empty()) {
                        v.uv0[0] = m.uv1[uv].x;
                        v.uv0[1] = m.uv1[uv].y;
                    }
                    out.vertices.push_back(v);
                    out.boundsMin = {std::min(out.boundsMin.x, pos.x), std::min(out.boundsMin.y, pos.y),
                                     std::min(out.boundsMin.z, pos.z)};
                    out.boundsMax = {std::max(out.boundsMax.x, pos.x), std::max(out.boundsMax.y, pos.y),
                                     std::max(out.boundsMax.z, pos.z)};
                }
                out.indices.push_back(it->second);
            }
        }
        part.indexCount = u32(out.indices.size()) - part.firstIndex;
        if (part.indexCount) out.parts.push_back(part);
    }
    return out;
}

}  // namespace k3d
