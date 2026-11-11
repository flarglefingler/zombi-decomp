#include "snd/snf/field.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "k3d/light.h"  // readModifierHeader
#include "snd/snf/bind_shape.h"  // finishBindShape

namespace snd {

namespace {

core::Vec3 readVec3(res::Reader& r) { return {r.readF32(), r.readF32(), r.readF32()}; }

// 0x835F40: tag 1's bind-space tree, one node: a box (0x548740: min, max, centre, then a 4-byte stream
// operation), a u16 count of vertex indices and that many u16s, then a u16 count of children and each child
// node in turn. Each node is a 0x30-byte object (0x835E00) with room for two children (+0x24, +0x28) before
// its index list (+0x2C): a third would overwrite the list's pointer, so the loader rejects it.
std::shared_ptr<const BindTreeNode> readBindTree(res::Reader& r, unsigned depth = 0) {
    if (depth > 64) throw core::LoadError("bind-space tree too deep");
    auto node = std::make_shared<BindTreeNode>();
    node->min = readVec3(r);
    node->max = readVec3(r);
    node->center = readVec3(r);
    r.skip(4);
    const u16 indices = r.readU16();
    for (u16 i = 0; i < indices; i++) node->vertices.push_back(r.readU16());
    const u16 children = r.readU16();
    if (children > 2) throw core::LoadError("bind-space tree node with more than two children");
    for (u16 i = 0; i < children; i++) node->child[i] = readBindTree(r, depth + 1);
    return node;
}

// A bind's shape data (0x859860): u32 aslotVersion, then u8-tagged fields until 0xFF.
void readBindShape(res::Reader& r, SoundField::Bind& b) {
    const u32 version = r.readU32();
    if (version < 6 || version >= 10) throw core::LoadError(core::format("bind shape version %u not supported", version));
    b.hasShape = true;
    b.aslotVersion = version;
    for (;;) {
        const u8 tag = r.readU8();
        if (tag == 0xFF) break;
        switch (tag) {
            case 1: b.tree = readBindTree(r); break;  // 0x859860 -> 0x835F40
            case 2: {  // mu_VectCount, then 2 points each
                const u32 n = r.readU32();
                for (u32 i = 0; i < 2 * n; i++) b.vects.push_back(readVec3(r));
                break;
            }
            case 3: b.type = r.readU32(); break;  // m_loadedBindType
            case 4: {
                const u8 n = r.readU8();
                for (u8 i = 0; i < n; i++) b.depths.push_back(r.readF32());
                if (n == 1) b.depths.push_back(0.0f);  // 0x859860: a single depth is the first of two, the second 0
                break;
            }
            case 5: {
                const u8 n = r.readU8();
                for (u8 i = 0; i < n; i++) b.angles.push_back(r.readF32());
                break;
            }
            case 6: {  // curve references
                const u8 n = r.readU8();
                for (u8 i = 0; i < n; i++) b.curves.push_back(r.readU32());
                break;
            }
            case 7:  // bounding box (0x548740)
                b.boxMin = readVec3(r);
                b.boxMax = readVec3(r);
                b.boxCenter = readVec3(r);
                r.skip(4);
                break;
            case 8: b.transitionFlag = r.readU32(); break;  // mu_TransitionFlag
            case 9:  // +0x48, +0x4C
                b.midFraction[0] = r.readF32();
                b.midFraction[1] = r.readF32();
                break;
            default: throw core::LoadError(core::format("bind shape tag %u not supported", tag));
        }
    }
    // Older data (0x859860's tail): a type 4 shape before version 7 has four depths, the last two copying the
    // first two; a type 5 line before version 8 has one depth, the second copying it; a shape without depths
    // gets the type's: four of 2.0 for a door quad, (2, 4, 2, 4) for a type 3, (0.25, 0.5, 0.25, 0.5) for a
    // perimeter, (1, 0) for a line.
    if (version < 7 && b.type == 4 && b.depths.size() >= 2) b.depths.assign({b.depths[0], b.depths[1], b.depths[0], b.depths[1]});
    if (version < 8 && b.type == 5 && !b.depths.empty()) b.depths.assign({b.depths[0], b.depths[0]});
    if (b.depths.empty()) {
        if (b.type == 2 || b.type == 6) b.depths.assign(4, 2.0f);
        else if (b.type == 3) b.depths.assign({2.0f, 4.0f, 2.0f, 4.0f});
        else if (b.type == 4) b.depths.assign({0.25f, 0.5f, 0.25f, 0.5f});
        else if (b.type == 5) b.depths.assign({1.0f, 0.0f});
    }
    finishBindShape(b);
}

// A bind (0x84BAD0).
SoundField::Bind readBind(res::Reader& r) {
    SoundField::Bind b;
    b.uid = r.readU32();
    r.skip(4);  // u_Color
    b.name = r.readFixedString(0x40);
    const u32 t = r.readU32();
    const u32 version = t >> 16, has = t & 0xFFFF;
    if (version < 4) {
        if (has) {
            r.readU32();  // data type
            readBindShape(r, b);
        }
        if (version < 3) r.skip(size_t(r.readU32()) * 4);
        if (version) b.sharedSlot = r.readU32();
    } else if (has) {
        b.sharedSlot = r.readU32();
        if (r.readU8()) readBindShape(r, b);
    }
    return b;
}

SoundField::Area readArea(res::Reader& r) {
    SoundField::Area a;
    a.uid = r.readU32();
    r.skip(4);
    a.name = r.readFixedString(0x40);
    const u32 version = r.readU32() >> 16;
    if (version < 4) {
        if (version < 3) r.skip(size_t(r.readU32()) * 4);
        if (version) r.readU32();
    }
    return a;
}

}  // namespace

const SoundField::Bind* SoundField::shapeOf(u32 layer, const Bind& b) const {
    if (b.hasShape) return &b;
    if (!b.sharedSlot) return nullptr;
    for (const Layer& l : layers) {
        for (const Bind& o : l.binds) {
            if (o.hasShape && o.sharedSlot == b.sharedSlot) return &o;
        }
    }
    return nullptr;
}

SoundField parseSoundField(const res::Resource& resource) {
    resource.expectTag("SNF");
    const u32 v = resource.version();  // snfVersion
    res::Reader r(resource.data());
    k3d::readModifierHeader(r);
    SoundField f;
    // Layers (0x835360).
    f.dataVersion = r.readU32();
    u32 shareAllBinds = 0;
    if (f.dataVersion == 2) shareAllBinds = r.readU32();
    else if (f.dataVersion >= 3) f.linkNewBinds = r.readU32();
    const u32 layerCount = f.dataVersion == 0 ? 1 : 2;
    for (u32 l = 0; l < layerCount; l++) {
        SoundField::Layer& layer = f.layers[l];
        if (!shareAllBinds || l == 0) {
            const u32 n = r.readU32();  // m_layer[faceIndex].u_BindCount
            for (u32 i = 0; i < n; i++) layer.binds.push_back(readBind(r));
        } else {
            layer.binds = f.layers[0].binds;
        }
        const u32 n = r.readU32();  // m_layer[faceIndex].u_AreaCount
        for (u32 i = 0; i < n; i++) layer.areas.push_back(readArea(r));
    }
    size_t at = r.pos();
    f.meshKey = resource.keyAt(at, r.readU32());  // m_ref.m_key
    for (f32& m : f.matrix) m = r.readF32();
    f.offset = readVec3(r);
    // Tail (0x7A48D0).
    if (v < 6) {
        r.readU32();          // u_Id
    } else {
        r.readU8();           // the activator (0x846F50): a micro id or an object
        r.readU32();
    }
    for (int i = 0; i < 2; i++) {
        at = r.pos();
        f.banks[i] = resource.keyAt(at, r.readU32());
        if (v < 2) break;
    }
    if (v != 0) f.activatorZ = r.readF32();
    if (v >= 3) {
        for (SoundField::Layer& layer : f.layers) {
            for (size_t i = 0; i < layer.binds.size(); i++) layer.sortedBinds.push_back(r.readU32());
        }
    }
    if (v > 3) f.flags = r.readU32();  // newSNF->m_snfFlags
    if (v > 6) f.rayDepth = r.readF32();
    for (SoundField::Layer& layer : f.layers) {
        if (layer.sortedBinds.size() != layer.binds.size()) {
            layer.sortedBinds.clear();
            for (u32 i = 0; i < layer.binds.size(); i++) layer.sortedBinds.push_back(i);
        }
        for (u32& i : layer.sortedBinds) {
            if (i >= layer.binds.size()) i = 0;
        }
    }
    return f;
}

AreaMesh::AreaMesh(const k3d::GeometricMesh& mesh) {
    for (const k3d::Element& e : mesh.elements) {
        for (size_t i = 0; i < e.triangles.size(); i++) {
            const k3d::Triangle& t = e.triangles[i];
            if (t.point[0] >= mesh.points.size() || t.point[1] >= mesh.points.size() || t.point[2] >= mesh.points.size()) continue;
            Tri tri;
            tri.a = mesh.points[t.point[0]];
            tri.b = mesh.points[t.point[1]];
            tri.c = mesh.points[t.point[2]];
            tri.tag = i < e.faceTags.size() ? e.faceTags[i] : 0;
            tri.minX = std::min({tri.a.x, tri.b.x, tri.c.x});
            tri.maxX = std::max({tri.a.x, tri.b.x, tri.c.x});
            tri.minY = std::min({tri.a.y, tri.b.y, tri.c.y});
            tri.maxY = std::max({tri.a.y, tri.b.y, tri.c.y});
            tris_.push_back(tri);
        }
    }
}

std::optional<AreaMesh::Hit> AreaMesh::below(core::Vec3 p, f32 depth) const {
    std::optional<Hit> best;
    for (const Tri& t : tris_) {
        if (p.x < t.minX || p.x > t.maxX || p.y < t.minY || p.y > t.maxY) continue;
        // Barycentric coordinates in the XY plane.
        const f32 d = (t.b.y - t.c.y) * (t.a.x - t.c.x) + (t.c.x - t.b.x) * (t.a.y - t.c.y);
        if (std::fabs(d) < 1e-9f) continue;
        const f32 u = ((t.b.y - t.c.y) * (p.x - t.c.x) + (t.c.x - t.b.x) * (p.y - t.c.y)) / d;
        const f32 w = ((t.c.y - t.a.y) * (p.x - t.c.x) + (t.a.x - t.c.x) * (p.y - t.c.y)) / d;
        const f32 s = 1 - u - w;
        constexpr f32 eps = -1e-5f;
        if (u < eps || w < eps || s < eps) continue;
        const f32 z = u * t.a.z + w * t.b.z + s * t.c.z;
        if (z > p.z || (depth > 0 && z < p.z - depth)) continue;
        if (!best || z > best->z) {
            best = Hit{{u16(t.tag & 0xFFFF), u16(t.tag >> 16)}, z};
        }
    }
    return best;
}

}  // namespace snd
