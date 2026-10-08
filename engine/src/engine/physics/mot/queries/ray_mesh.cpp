// The triangle mesh's ray casts (vt+0xC 0x8F3B30 -> 0x8881A0 -> 0x888910, vt+0x10 0x8F3B10 ->
// 0x8883A0; docs/formats/motion_library.md 9.3): the tree's segment walk (0x886F60) gives the
// triangles the segment may cross, each one (filtered by its own material when the mesh has
// per-triangle materials) tested by Möller–Trumbore (0x888DB0, its barycentric slack 1e−5); the
// cast keeps every crossing whose triangle faces the ray (its normal, (P1 − P0) × (P2 − P1)
// normalised, at most 0 along the direction), one hit each, its sub-index the triangle's
// original index; the any-hit test stops at the first crossing facing it strictly (below 0). The
// record's flag 0x80 (+0x10) takes the back faces too (0x888CB7, 0x88883F): the sound
// propagation's ray sets it (docs/formats/sound.md, Field cutoff and propagation).
#include <algorithm>
#include <cmath>

#include "mot/material.h"
#include "mot/shapes/shape_mesh.h"

namespace mot {

namespace {

struct Triangle {
    Vec3 p0, p1, p2;  // scaled by the shape's scale
    Vec3 normal;      // unit
};

// 0x888910's (and 0x8883A0's) triangle: the points scaled lane by lane, the normal e1 × e2 with
// e1 = P1 − P0, e2 = P2 − P1, normalised by 1 / √((ny² + nx²) + nz²)
Triangle triangleOf(const MeshData& m, u32 k, Vec3 s) {
    const auto& t = m.triangles()[k];
    const Vec3 a = m.points()[t[0]], b = m.points()[t[1]], c = m.points()[t[2]];
    Triangle r;
    r.p0 = {a.x * s.x, a.y * s.y, a.z * s.z};
    r.p1 = {b.x * s.x, b.y * s.y, b.z * s.z};
    r.p2 = {c.x * s.x, c.y * s.y, c.z * s.z};
    const f32 e1x = r.p1.x - r.p0.x, e1y = r.p1.y - r.p0.y, e1z = r.p1.z - r.p0.z;
    const f32 e2x = r.p2.x - r.p1.x, e2y = r.p2.y - r.p1.y, e2z = r.p2.z - r.p1.z;
    const f32 nx = e2z * e1y - e2y * e1z;
    const f32 ny = e2x * e1z - e2z * e1x;
    const f32 nz = e2y * e1x - e2x * e1y;
    const f32 inv = 1.0f / std::sqrt((ny * ny + nx * nx) + nz * nz);
    r.normal = {nx * inv, ny * inv, nz * inv};
    return r;
}

// 0x888DB0: the ray (origin, delta) against the triangle; the distance along the unit direction
bool rayTriangle(const Triangle& tri, Vec3 o, Vec3 delta, f32& t) {
    const f32 eps = 1e-05f;  // the triangle's +0x54 (0x3727C5AC)
    const Vec3 P0 = tri.p0, P1 = tri.p1, P2 = tri.p2;
    const f32 e2y = P2.y - P0.y, e2z = P2.z - P0.z, e1x = P1.x - P0.x, e1y = P1.y - P0.y;
    const f32 e2x = P2.x - P0.x, e1z = P1.z - P0.z;
    const f32 inv = 1.0f / std::sqrt((delta.y * delta.y + delta.x * delta.x) + delta.z * delta.z);
    const f32 ux = delta.x * inv, uy = delta.y * inv, uz = delta.z * inv;
    const f32 px = uy * e2z - uz * e2y;
    const f32 py = uz * e2x - ux * e2z;
    const f32 pz = ux * e2y - uy * e2x;
    const f32 det = (py * e1y + px * e1x) + pz * e1z;
    if (det == 0.0f) return false;
    const f32 sx = o.x - P0.x, sz = o.z - P0.z;
    const f32 id = 1.0f / det;
    const f32 sy = o.y - P0.y;
    const f32 u = ((sy * py + sx * px) + sz * pz) * id;
    const f32 neps = -eps;
    if (neps > u) return false;
    const f32 lim = eps + 1.0f;
    if (u > lim) return false;
    const f32 qx = sy * e1z - sz * e1y;
    const f32 qy = sz * e1x - sx * e1z;
    const f32 qz = sx * e1y - sy * e1x;
    const f32 v = ((qy * uy + qx * ux) + qz * uz) * id;
    if (neps > v) return false;
    if (v + u > lim) return false;
    t = ((qx * e2x + qy * e2y) + qz * e2z) * id;
    const f32 dd = (delta.x * delta.x + delta.y * delta.y) + delta.z * delta.z;
    return t >= 0.0f && dd >= t * t;
}

// [I] The mesh's tree isn't built (docs/deviations.md T52): the triangles whose box, scaled and
// widened by a margin above Möller–Trumbore's slack, meets the segment's, in their index order
// (the tree's walk gives the same triangles' crossings in its own order, which only ties show)
template <class Fn>
void candidates(const ShapeMesh& m, const RayDescriptor& r, Fn&& fn) {
    const MeshData& data = *m.data;
    const Vec3 a = r.origin;
    const Vec3 b{a.x + r.dir.x * r.length, a.y + r.dir.y * r.length, a.z + r.dir.z * r.length};
    const Vec3 lo{std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
    const Vec3 hi{std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
    const Vec3 s = m.scale;
    const auto& tris = data.triangles();
    const auto& pts = data.points();
    for (u32 k = 0; k < tris.size(); k++) {
        const Vec3 p = pts[tris[k][0]], q = pts[tris[k][1]], w = pts[tris[k][2]];
        const f32 x0 = std::min({p.x * s.x, q.x * s.x, w.x * s.x}), x1 = std::max({p.x * s.x, q.x * s.x, w.x * s.x});
        const f32 y0 = std::min({p.y * s.y, q.y * s.y, w.y * s.y}), y1 = std::max({p.y * s.y, q.y * s.y, w.y * s.y});
        const f32 z0 = std::min({p.z * s.z, q.z * s.z, w.z * s.z}), z1 = std::max({p.z * s.z, q.z * s.z, w.z * s.z});
        const f32 margin = ((x1 - x0) + (y1 - y0) + (z1 - z0)) * 1e-4f + 1e-4f;
        if (x0 - margin > hi.x || lo.x > x1 + margin || y0 - margin > hi.y || lo.y > y1 + margin ||
            z0 - margin > hi.z || lo.z > z1 + margin)
            continue;
        if (!fn(k)) return;
    }
}

// The per-triangle material filter (0x888A1C): the triangle's own material's queriesFlags
// against the record's materials' masks; the mesh's material when it has no per-triangle ones
// (the per-body filter tested that, 0x8D41F0)
const Material* filteredMaterial(const ShapeMesh& m, const QueryRecord& q, u32 k, bool& pass) {
    pass = true;
    if (m.triangleMaterial.empty()) return m.hitMaterial();
    const Material* mat = m.materialOf(k);
    if (!mat) mat = &Material::defaultMaterial();
    pass = (q.materialAny & mat->queriesFlags) != 0 && (mat->queriesFlags & q.materialAll) == q.materialAll;
    return mat;
}

}  // namespace

bool ShapeMesh::castRay(const QueryRecord& q, ShapeHits& hits) const {
    // 0x888910
    const RayDescriptor& r = q.ray;
    const Vec3 o = r.origin;
    const Vec3 delta{r.dir.x * r.length, r.dir.y * r.length, r.dir.z * r.length};
    hits.clear();
    candidates(*this, r, [&](u32 k) {
        bool pass = true;
        const Material* mat = filteredMaterial(*this, q, k, pass);
        if (!pass) return true;
        const Triangle tri = triangleOf(*data, k, scale);
        f32 t = 0.0f;
        if (!rayTriangle(tri, o, delta, t)) return true;
        const Vec3 n = tri.normal, d = r.dir;
        if ((d.y * n.y + d.x * n.x) + d.z * n.z > 0.0f && !(q.flags & 0x80)) return true;  // a back face
        ShapeHit h;
        h.distance = t;
        h.point = {o.x + d.x * t, o.y + d.y * t, d.z * t + o.z};
        h.normal = n;
        h.material = mat;
        h.subIndex = data->originalIndex(k);
        hits.push_back(h);
        return true;
    });
    return !hits.empty();
}

bool ShapeMesh::anyRayHit(const QueryRecord& q) const {
    // 0x8883A0
    const RayDescriptor& r = q.ray;
    const Vec3 o = r.origin;
    const Vec3 delta{r.dir.x * r.length, r.dir.y * r.length, r.dir.z * r.length};
    bool hit = false;
    candidates(*this, r, [&](u32 k) {
        bool pass = true;
        filteredMaterial(*this, q, k, pass);
        if (!pass) return true;
        const Triangle tri = triangleOf(*data, k, scale);
        f32 t = 0.0f;
        if (!rayTriangle(tri, o, delta, t)) return true;
        const Vec3 n = tri.normal, d = r.dir;
        if ((n.y * d.y + n.x * d.x) + n.z * d.z >= 0.0f && !(q.flags & 0x80)) return true;  // a back face (or edge-on)
        hit = true;
        return false;
    });
    return hit;
}

}  // namespace mot
