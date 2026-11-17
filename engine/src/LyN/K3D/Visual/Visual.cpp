#include "K3D/Visual/Visual.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <unordered_map>

#include "K3D/Lights.h"  // readModifierHeader

namespace LyN::K3D {
namespace {

constexpr u32 kMeshMagic = 0xC0DEC0DE;
constexpr u32 kMinMeshVersion = 0x2D;

u16 be16(const u8* p) { return u16((p[0] << 8) | p[1]); }
i16 beS16(const u8* p) { return i16(be16(p)); }
f32 beF32(const u8* p) {
    u32 v = (u32(p[0]) << 24) | (u32(p[1]) << 16) | (u32(p[2]) << 8) | p[3];
    f32 f;
    std::memcpy(&f, &v, 4);
    return f;
}

f32 halfToFloat(u16 h) {
    u32 sign = (h >> 15) & 1, exp = (h >> 10) & 0x1F, frac = h & 0x3FF;
    f32 v;
    if (exp == 0) {
        v = std::ldexp(f32(frac), -24);
    } else if (exp == 31) {
        v = frac ? std::numeric_limits<f32>::quiet_NaN() : std::numeric_limits<f32>::infinity();
    } else {
        v = std::ldexp(f32(frac | 0x400), int(exp) - 25);
    }

    return sign ? -v : v;
}

// Vertex layout from the format ID bits, following the engine's vertex format builder
// (0x4C51F0) and its type table (0x5BA940). See tools/zombi/geo_gpu.py.
struct VertexLayout {
    bool ok = false;
    u32 stride = 0;
    int position = -1;
    bool compressedPosition = false;  // SHORT4: xyz * (w * scale) + center (uncompressPos)
    int uv0 = -1, uv1 = -1;
    bool halfUv = false;
    int normal = -1;
    int tangent = -1;
    int color0 = -1;
    int blendWeights = -1, blendIndices = -1;  // bit 0x40 (K3D/Visual/Skin.h)
    bool floatWeights = false;                 // FLOAT4 weights (without 0x800), else UBYTE4N
};

VertexLayout layoutFor(u32 fmt) {
    VertexLayout l;
    u32 off = 0;
    if (fmt & 0x1) {
        l.position = int(off);
        l.compressedPosition = (fmt & 0x4800) == 0x4800;
        off += l.compressedPosition ? 8 : 12;
    }

    l.halfUv = (fmt & 0x800) != 0;
    if (fmt & 0x2) {
        l.uv0 = int(off);
        off += l.halfUv ? 4 : 8;
    }

    if (fmt & 0x4) {
        l.uv1 = int(off);
        off += l.halfUv ? 4 : 8;
    }

    if (fmt & 0x8) {
        l.color0 = int(off);
        off += 4;
    }  // UBYTE4N

    if (fmt & 0x8000) off += 4;  // color1
    if (fmt & 0x10) {
        l.normal = int(off);
        off += 4;
    }

    if (fmt & 0x20) {
        l.tangent = int(off);
        off += 4;
    }  // UBYTE4N, * 2 - 1 like the normal

    if (fmt & 0x40) {
        // The blend weights (usage BLENDWEIGHT 0: FLOAT4, or UBYTE4N with 0x800) and indices
        // (BLENDWEIGHT 1, UBYTE4: the shader's int4 f4_Geom1). [I] The packed variant (0x40000000:
        // indices 2 bytes in) isn't in any shipped mesh.
        if (fmt & 0x40000000) return l;
        l.blendWeights = int(off);
        l.floatWeights = !(fmt & 0x800);
        off += l.floatWeights ? 16 : 4;
        l.blendIndices = int(off);
        off += 4;
    }

    l.stride = off;
    l.ok = l.position >= 0;
    return l;
}

// The rest of the data after the GPU buffers: the vertex declaration, the bounding volume, the
// octree and the depth batch bytes (0x528190).
void readTail(LyN::Resource::Reader& r, GeometricMesh& m, GpuMesh& g);

// The data after the CPU mesh (zd_K3D_geometric_Load, 0x528190). Returns false when the
// mesh uses something not handled yet, or has no GPU buffers (collision meshes); the caller then
// renders the CPU mesh instead. The per-triangle game materials and the octree are read either way
// when the layout allows (tailRead).
bool readGpu(LyN::Resource::Reader& r, GeometricMesh& m) {
    // The mesh modifiers (0x54ABA0: the registry's id, then its own load), until 0xFFFFFFFF. Only
    // the skin (K3D/Visual/Skin.h) is read; a mesh with another (Sinus, Gpu Morph, Morphing, Recompute
    // Normals...) isn't drawn from its GPU data yet.
    for (u32 id = r.readU32(); id != 0xFFFFFFFF; id = r.readU32()) {
        if (id != kMeshModifierSkin || m.skin) return false;
        m.skin = std::make_shared<const Skin>(Skin::read(r));
    }

    if (r.readU32() != 0) r.skip(400);            // normal blend params
    r.readU32();                                  // +0xC0
    r.skip(4);
    if (r.readU32() != 0) {                       // per-triangle game-material ids (+0x8C, read by 0x511E00)
        m.triangleMaterials.resize(m.elements.size());
        for (auto& list : m.triangleMaterials) {
            list.resize(r.readU32());
            for (auto& ids : list) {
                ids.first = r.readU16();
                ids.second = r.readU16();
            }
        }
    }

    GpuMesh g;
    bool usable = true;                           // both GPU blocks present, in a layout read here
    if (r.readU32() != 0) {                       // vertex buffer (0x4A1950)
        u32 marker = r.readU32();
        u32 size = r.readU32();
        if (marker > 0xC0DE0000) r.skip(12);
        if (marker > 0xC0DE0001) r.skip(4);
        const u8* vb = r.take(size);
        g.vertices.assign(vb, vb + size);
    } else {
        usable = false;
    }

    if (r.readU32() != 0) {                       // index block (0x4A1280)
        u32 indexMarker = r.readU32();
        if (indexMarker & 0xF000) return false;   // newer layout, not handled yet
        u32 nGroups = r.readU32();
        u32 nBuffers = r.readU32();
        r.readU32();
        for (u32 i = 0; i < nGroups; i++) {
            GpuMesh::Group gr;
            gr.indexCount = r.readU32();
            gr.firstIndex = r.readU32();
            r.readU32();  // triangle count
            gr.materialId = r.readU32();
            r.readU32();
            g.groups.push_back(gr);
        }

        for (u32 b = 0; b < nBuffers; b++) {       // 0x4A1070
            u32 bm = r.readU32();
            u32 count = r.readU32();
            u32 elemSize = r.readU32();

            if (bm > 0xC0DE0000) r.readU32();     // restart value
            u32 vertexCount = r.readU32();
            const u8* data = r.take(size_t(count) * elemSize);
            if (b != 0) continue;                  // buffer 1: purpose unknown
            if (elemSize != 2 && elemSize != 4) {
                usable = false;
                continue;
            }

            g.vertexCount = vertexCount;
            g.indices.resize(count);
            for (u32 i = 0; i < count; i++) {
                const u8* p = data + size_t(i) * elemSize;
                g.indices[i] = elemSize == 2 ? be16(p) : (u32(be16(p)) << 16) | be16(p + 2);
            }
        }
    } else {
        usable = false;
    }

    if (!usable) {
        // Nothing to draw from; the tail still has the collision octree. A tail that doesn't read
        // costs only the octree (the DYN then tests every triangle).
        try {
            readTail(r, m, g);
            m.tailRead = true;
        } catch (const Gear::LoadError&) {
            m.octree = {};
        }

        m.gpu = std::move(g);
        return false;
    }

    readTail(r, m, g);
    m.tailRead = true;
    m.gpu = std::move(g);
    m.hasGpu = true;

    return true;
}

void readTail(LyN::Resource::Reader& r, GeometricMesh& m, GpuMesh& g) {
    g.vertexFormat = r.readU32();
    r.skip(size_t(r.readU32()) * 2);              // u16 per vertex (+0xD0), meaning unknown
    r.readU32();                                  // +0xC

    // The bounding volume, the visual's +0x10 (which the visual instance shares as its +0x60,
    // 0x7DCB00 -> 0x4D0760, and objects are placed in sectors by): 1 a box (0xB6EF90, loaded by
    // 0xB72400; nearly every mesh), 0 a sphere (0xB654A0, loaded by 0xB66F70; a handful), anything
    // else the constructor's box (0x4CB4F0) fitted to the points (vt+0x60 = 0xB6FCF0), nothing read.
    g.boundsType = r.readU32();
    if (g.boundsType == 0) {
        r.skip(12);                               // u32_Version, mu32_Flags (0xB6CCD0), u32_Version
        g.boundsCenter = {r.readF32(), r.readF32(), r.readF32()};
        g.boundsRadius = r.readF32();
    } else if (g.boundsType == 1) {
        r.skip(12);                               // u32_Version, mu32_Flags, version
        g.boundsCenter = {r.readF32(), r.readF32(), r.readF32()};
        g.boundsHalf = {r.readF32(), r.readF32(), r.readF32()};
        g.hasBounds = true;
    }

    {
        // Then (version > 0x1F) a u16 node count and, when it isn't 0, the octree (0x52AF40: m_Min,
        // m_Max, then per node 3 + 3 quantised bytes and a u16 whose low bits 0 give info >> 2 lists
        // of {u16 element, u16 n, n x u16 triangle}); then (version > 0x24) the depth batch bytes
        // +0x90..+0x93: a flag, two counts summed, and the batch's group index.
        if (m.version > 0x24 && r.remaining() >= 6) {
            const u16 nodes = r.readU16();
            if (nodes != 0) {
                Octree& o = m.octree;
                o.min = {r.readF32(), r.readF32(), r.readF32()};
                o.max = {r.readF32(), r.readF32(), r.readF32()};
                o.nodes.resize(nodes);
                for (Octree::Node& node : o.nodes) {
                    for (u8& q : node.qmin) q = r.readU8();
                    for (u8& q : node.qmax) q = r.readU8();
                    node.info = r.readU16();
                    node.lists.resize((node.info & 3) == 0 ? node.info >> 2 : 0);
                    for (Octree::List& list : node.lists) {
                        list.element = r.readU16();
                        list.triangles.resize(r.readU16());
                        for (u16& t : list.triangles) t = r.readU16();
                    }
                }
            }

            u8 batch[4];
            for (u8& b : batch) b = r.readU8();

            // 0x529D70 builds the batch when the flag and +0x92 are set; the flag alone already
            // takes the last group out of the parts
            g.hasDepthBatch = batch[0] != 0;
            if (batch[0] && batch[2] && batch[3] + 1u == g.groups.size()) g.depthBatchGroups = u32(batch[1]) + batch[2];
        }
    }
}

std::vector<Gear::Vec3> readVec3s(LyN::Resource::Reader& r, u32 n) {
    std::vector<Gear::Vec3> v(n);
    for (auto& p : v) p = {r.readF32(), r.readF32(), r.readF32()};
    return v;
}

std::vector<Gear::Vec2> readVec2s(LyN::Resource::Reader& r, u32 n) {
    std::vector<Gear::Vec2> v(n);
    for (auto& p : v) p = {r.readF32(), r.readF32()};
    return v;
}

// zd_K3D_geometric_Load (0x528190), versions >= 45 (shipped data is 47).
void readGeometric(LyN::Resource::Reader& r, GeometricMesh& m) {
    if (r.readU32() != kMeshMagic) throw Gear::LoadError("mesh without 0xC0DEC0DE marker (old format)");
    m.version = r.readU32();
    if (m.version < kMinMeshVersion) throw Gear::LoadError(Gear::format("mesh version %u not supported", m.version));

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

        // Colour indices and more, skipped by the engine on PC; the last 4 bytes carry the
        // sound-field area IDs on SNF meshes.
        e.faceTags.resize(nTris);
        for (u32& tag : e.faceTags) {
            const u8* rec = r.take(0x12);
            tag = u32(Gear::readU16(rec + 14)) | (u32(Gear::readU16(rec + 16)) << 16);
        }

        if (m.flags & 0x4000) e.faceNormals = readVec3s(r, nTris);  // collision meshes (COB)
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

    readGpu(r, m);
}

// skinned: the blend weights and indices too (RenderMesh::blend), for a mesh with a skin.
bool buildFromGpu(const GeometricMesh& m, RenderMesh& out, bool skinned = false) {
    const GpuMesh& g = m.gpu;
    VertexLayout l = layoutFor(g.vertexFormat);
    if (!l.ok || size_t(l.stride) * g.vertexCount != g.vertices.size()) return false;
    if (skinned && l.blendWeights < 0) return false;
    if (l.compressedPosition && !g.hasBounds && m.points.empty()) return false;

    // VS_CompressedPosParam: the centre and largest half extent of the box around the CPU points.
    // The stored bounding volume is that box for 10,365 of the 10,522 compressed meshes; the other
    // 157 (VFX and gore pieces: VFX_Neon_Metal's is a 3 m box around its glow) only decode to their
    // points with the points' own box.
    Gear::Vec3 center = g.boundsCenter, half = g.boundsHalf;
    if (!m.points.empty()) {
        Gear::Vec3 lo = m.points[0], hi = m.points[0];
        for (const Gear::Vec3& p : m.points) {
            lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
            hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
        }

        center = (lo + hi) * 0.5f;
        half = (hi - lo) * 0.5f;
    }

    f32 scale = std::max({half.x, half.y, half.z}) / (32767.0f * 32767.0f);

    out.vertices.resize(g.vertexCount);
    if (skinned) out.blend.resize(g.vertexCount);
    out.hasColor = l.color0 >= 0;
    for (u32 i = 0; i < g.vertexCount; i++) {
        const u8* v = g.vertices.data() + size_t(i) * l.stride;
        Vertex& o = out.vertices[i];
        const u8* p = v + l.position;

        if (l.compressedPosition) {
            f32 w = f32(beS16(p + 6)) * scale;
            o.position[0] = center.x + f32(beS16(p)) * w;
            o.position[1] = center.y + f32(beS16(p + 2)) * w;
            o.position[2] = center.z + f32(beS16(p + 4)) * w;
        } else {
            for (int c = 0; c < 3; c++) o.position[c] = beF32(p + 4 * c);
        }

        if (l.normal >= 0) {
            for (int c = 0; c < 3; c++) o.normal[c] = (f32(v[l.normal + c]) - 127.5f) / 127.5f;
        } else {
            o.normal[2] = 1;
        }

        if (l.tangent >= 0) {
            for (int c = 0; c < 4; c++) o.tangent[c] = (f32(v[l.tangent + c]) - 127.5f) / 127.5f;
            o.tangent[3] = o.tangent[3] < 0 ? -1.0f : 1.0f;
        } else {
            o.tangent[0] = 1;
            o.tangent[3] = 1;
        }

        for (int c = 0; c < 4; c++) o.color[c] = l.color0 >= 0 ? f32(v[l.color0 + c]) / 255.0f : 1.0f;
        if (skinned) {
            // UBYTE4N weights are byte / 255, FLOAT4 ones big-endian floats (0x4C4AA0 swaps them, not
            // the bytes); the indices are the bytes as stored
            BlendVertex& b = out.blend[i];
            for (int c = 0; c < 4; c++) {
                b.weights[c] = l.floatWeights ? beF32(v + l.blendWeights + 4 * c) : f32(v[l.blendWeights + c]) / 255.0f;
                b.indices[c] = v[l.blendIndices + c];
            }
        }

        int uvs[2] = {l.uv0, l.uv1};
        f32* dst[2] = {o.uv0, o.uv1};
        for (int u = 0; u < 2; u++) {
            if (uvs[u] < 0) continue;
            const u8* q = v + uvs[u];
            dst[u][0] = l.halfUv ? halfToFloat(be16(q)) : beF32(q);
            dst[u][1] = l.halfUv ? halfToFloat(be16(q + 2)) : beF32(q + 4);
        }
    }

    for (u32 idx : g.indices) {
        if (idx >= g.vertexCount) return false;
    }

    out.indices = g.indices;

    // With a depth batch the last group is the batch, not a part (0x529D70)
    const size_t groups = g.hasDepthBatch && !g.groups.empty() ? g.groups.size() - 1 : g.groups.size();
    for (size_t i = 0; i < groups; i++) {
        const auto& gr = g.groups[i];
        if (size_t(gr.firstIndex) + gr.indexCount > out.indices.size()) return false;
        MeshPart part;
        part.firstIndex = gr.firstIndex;
        part.indexCount = gr.indexCount;

        // The loader replaces 0xFFFFFFFF with the element's material ID (last element if
        // there are more groups than elements).
        if (gr.materialId != 0xFFFFFFFF) {
            part.materialId = u16(gr.materialId);
        } else if (!m.elements.empty()) {
            part.materialId = m.elements[std::min(i, m.elements.size() - 1)].materialId;
        }

        part.depthBatch = i < g.depthBatchGroups;
        if (part.indexCount) out.parts.push_back(part);
    }

    return true;
}

}  // namespace

Visual parseVisual(const LyN::Resource::Resource& resource) {
    resource.expectTag("VISU");
    LyN::Resource::Reader r(resource.data());
    Visual v;
    u32 type = r.readU32();

    if (type == u32(VisualType::Lod)) {
        v.type = VisualType::Lod;
        r.readU16();  // mu16_VISFlags
        r.skip(0x28);  // bounding volume (0x548740: t_Min, t_Max, t_Center, 4 bytes), zero in every file

        // 0x5379E0: u8, then (when it isn't 0) six {f32 distance, visual reference}
        v.lod.hasLevels = r.readU8() != 0;
        if (v.lod.hasLevels) {
            for (int i = 0; i < 6; i++) {
                v.lod.distances[i] = r.readF32();
                v.lod.levels[i] = r.readU32();
            }
        }

        if (!v.lod.hasLevels || !v.lod.levels[0]) throw Gear::LoadError("LOD set without a first level");
        return v;
    }

    if (type != u32(VisualType::Mesh)) throw Gear::LoadError(Gear::format("visual type %u not supported", type));
    v.mesh.visFlags = r.readU16();
    r.skip(0x28);  // bounding volume
    readGeometric(r, v.mesh);

    return v;
}

// The visual's bounding volume (0x528190, +0x10): the stored box or sphere, else the box around
// the points (0xB6FCF0). A mesh whose GPU part isn't read here (readGpu gave up before the volume)
// gets the points' box too, which is what the stored box is for nearly every mesh.
RenderMesh::Volume meshVolume(const GeometricMesh& m) {
    RenderMesh::Volume v;
    if (m.hasGpu && m.gpu.boundsType == 1) {
        v.center = m.gpu.boundsCenter;
        v.half = m.gpu.boundsHalf;
        return v;
    }

    if (m.hasGpu && m.gpu.boundsType == 0) {
        v.sphere = true;
        v.center = m.gpu.boundsCenter;
        v.radius = m.gpu.boundsRadius;
        return v;
    }

    if (m.points.empty()) return v;
    Gear::Vec3 lo = m.points[0], hi = m.points[0];
    for (const Gear::Vec3& p : m.points) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    }

    v.center = (lo + hi) * 0.5f;
    v.half = hi - v.center;
    return v;
}

RenderMesh buildRenderMesh(const GeometricMesh& m) {
    RenderMesh out;
    constexpr f32 inf = std::numeric_limits<f32>::infinity();
    out.boundsMin = {inf, inf, inf};
    out.boundsMax = {-inf, -inf, -inf};

    // A skinned mesh is drawn from its CPU mesh here, as before the skins were read (the exe draws
    // one no skeleton bound with an identity palette, 0x5198C0, at its object's matrix: the same
    // bind pose); buildSkinnedRenderMesh is the skinned draws' (docs/formats/visual.md)
    if (m.hasGpu && !m.skin && buildFromGpu(m, out)) {
        for (const Vertex& v : out.vertices) {
            out.boundsMin = {std::min(out.boundsMin.x, v.position[0]), std::min(out.boundsMin.y, v.position[1]),
                             std::min(out.boundsMin.z, v.position[2])};
            out.boundsMax = {std::max(out.boundsMax.x, v.position[0]), std::max(out.boundsMax.y, v.position[1]),
                             std::max(out.boundsMax.z, v.position[2])};
        }

        out.volume = meshVolume(m);
        return out;
    }

    out = RenderMesh{};
    out.boundsMin = {inf, inf, inf};
    out.boundsMax = {-inf, -inf, -inf};
    out.volume = meshVolume(m);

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
                    throw Gear::LoadError("triangle index out of range");
                }

                u16 tg = m.tangents.empty() ? 0 : t.tangent[c];
                u16 bn = m.binormals.empty() ? 0 : t.binormal[c];
                u64 key = u64(p) | (u64(uv) << 16) | (u64(n) << 32) | (u64(tg) << 48);
                auto [it, inserted] = remap.try_emplace(key, u32(out.vertices.size()));

                if (inserted) {
                    Vertex v{};
                    Gear::Vec3 pos = m.points[p];
                    v.position[0] = pos.x;
                    v.position[1] = pos.y;
                    v.position[2] = pos.z;
                    Gear::Vec3 nrm = m.normals.empty() ? Gear::Vec3{0, 0, 1} : m.normals[n];
                    v.normal[0] = nrm.x;
                    v.normal[1] = nrm.y;
                    v.normal[2] = nrm.z;
                    v.tangent[0] = 1;
                    v.tangent[3] = 1;
                    if (tg < m.tangents.size()) {
                        Gear::Vec3 tv = m.tangents[tg];
                        v.tangent[0] = tv.x;
                        v.tangent[1] = tv.y;
                        v.tangent[2] = tv.z;
                        if (bn < m.binormals.size()) {
                            v.tangent[3] = Gear::dot(Gear::cross(nrm, tv), m.binormals[bn]) < 0 ? -1.0f : 1.0f;
                        }
                    }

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

RenderMesh buildSkinnedRenderMesh(const GeometricMesh& m) {
    RenderMesh out;
    if (!m.skin || !m.hasGpu || !buildFromGpu(m, out, true)) return RenderMesh{};
    constexpr f32 inf = std::numeric_limits<f32>::infinity();
    out.boundsMin = {inf, inf, inf};
    out.boundsMax = {-inf, -inf, -inf};
    for (const Vertex& v : out.vertices) {
        out.boundsMin = {std::min(out.boundsMin.x, v.position[0]), std::min(out.boundsMin.y, v.position[1]),
                         std::min(out.boundsMin.z, v.position[2])};
        out.boundsMax = {std::max(out.boundsMax.x, v.position[0]), std::max(out.boundsMax.y, v.position[1]),
                         std::max(out.boundsMax.z, v.position[2])};
    }

    out.volume = meshVolume(m);
    return out;
}

// zd_VIS_LoadCallback (0x7DCEB0). Every .vii in the game is version 40 and reads to its end.
VisualInstance parseVisualInstance(const LyN::Resource::Resource& resource) {
    resource.expectTag("VIS");
    const u32 version = resource.version();
    if (version < 0x1B || version > 40) {
        throw Gear::LoadError(Gear::format("visual instance version %u not supported", version));
    }

    LyN::Resource::Reader r(resource.data());
    VisualInstance vi;
    vi.modifierFlags = readModifierHeader(r).flags;  // zd_FileHeader
    vi.drawMask = r.readU32();
    vi.visualKey = r.readU32();
    vi.materialListKey = r.readU32();
    vi.zList = r.readU8();
    vi.lightMask = r.readU8();       // mu8_LightMask
    vi.postRenderMask = r.readU8();  // mu8_PostRenderMask
    if (version > 0x26) vi.lightmapGroup = r.readU8();
    r.skip(4 + 4);                   // mu32_ColorObject, a float (+0xA4)
    vi.farCullFactor = r.readF32();  // +0xA8 mf32_AutoFarCullDistFactor
    if (version > 0x27) vi.depthFactor = r.readF32();  // +0xAC
    if (version > 0x23) vi.viewportVisibility = r.readU32();  // viewportVisibilityFlags (+0x88)
    if (version < 0x19) r.skip(8);
    if (r.readU32() != 0) r.skip(4);  // u32_LightmapVersion

    r.skip(12);                      // f32_Value, mf32_LMMul, mu32_SpecFlags
    if (r.readU32() != 0) r.skip(25);  // useSortingPlane: position, normal, priority
    if (r.readU32() != 0) {          // sdw
        u32 v = r.readU32();
        if (v != 0) {
            r.skip(20);
            if (v > 4) r.skip(4);
            r.skip(16);
            if (v < 2) r.skip(2);
            r.skip(4);
            if (v == 3) r.skip(4);
            r.skip(12);
        }

        r.skip(4);
    }

    vi.instanceFlags = r.readU32();
    if (vi.instanceFlags & 0xEBD008) vi.instanceFlags &= 0xFF142FF7;
    r.skip(4);  // mu32_EditorDrawFlags
    for (f32& e : vi.extra) e = r.readF32();
    vi.instanceColor = r.readU32();
    vi.colors[0] = r.readU32();
    vi.colors[1] = r.readU32();

    // Then (version > 0x1A) the extension list; no shipped .vii has one.
    return vi;
}

f32 cullDistance(const RenderMesh::Volume* volume, const Gear::Mat4& m, f32 factor) {
    constexpr f32 kDefault = 10000.0f;  // 0x4D06D0: +0x64 = 0x461C4000
    if (!volume) return kDefault;       // 0x4D1D70: no volume, nothing is made
    const f32 radius = volume->sphere ? volume->radius : Gear::length(volume->half);  // vt+0x44: 0xB70B40
    f32 widest = 0;  // the largest of the three axes' squared lengths, then its root
    for (int axis = 0; axis < 3; axis++) {
        const f32 x = m.m[axis * 4], y = m.m[axis * 4 + 1], z = m.m[axis * 4 + 2];
        const f32 squared = x * x + y * y + z * z;
        if (widest - squared < 0.0f) widest = squared;
    }

    constexpr f32 kPerRadius = 100.0f;  // 0xC6B154
    return std::sqrt(widest) * (radius * kPerRadius) * factor;
}

void VisualInstance::instanceColorRgba(f32 out[4]) const {
    for (int c = 0; c < 4; c++) out[c] = f32((instanceColor >> (8 * c)) & 0xFF) / 255.0f;
}

}  // namespace LyN::K3D
