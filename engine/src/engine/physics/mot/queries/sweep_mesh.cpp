// The sweeps against a triangle mesh (0x8C5230 a sphere, 0x8C5D10 a capsule; docs/formats/
// motion_library.md 9.3), in the mesh's frame: the triangles the swept shape's box may meet (the
// tree's walk, 0x886F60), each keyed by how far the shape must travel along the direction before
// its leading point reaches the triangle's nearest vertex (the vertices' least projection less the
// leading point's projection and the radius), sorted by that key (a binary search, an equal key
// before), then scanned in that order until a key passes the nearest hit's distance: a triangle
// facing the sweep (its normal (P1 − P0) × (P2 − P0) at most 0 along the direction) that passes
// its own material's filter gets the conservative advancement against it (the triangle's
// routines, 32 iterations), and the nearest time is kept (a strictly nearer one replaces it). The
// one hit, when any advancement hit, at the nearest triangle's point with its normal, its
// sub-index the triangle's original index. The shape's scale (+0x2C) scales the points.
#include <algorithm>
#include <bit>
#include <cmath>

#include "mot/material.h"
#include "mot/queries/conservative_advance.h"
#include "mot/queries/sweep_shapes.h"
#include "mot/shapes/shape_mesh.h"

namespace mot {

namespace {

struct Keyed {
    u16 triangle;
    f32 key;
};

// [I] The mesh's tree isn't built (docs/deviations.md T52): the triangles whose box, scaled and
// widened by a margin, meets the swept box (the segment from `c` along `d` × `length`, widened by
// `e`), in index order; the tree's walk gives a superset in its own order, which only equal keys
// show
template <class Fn>
void sweptCandidates(const ShapeMesh& m, Vec3 c, Vec3 d, f32 length, Vec3 e, Fn&& fn) {
    const MeshData& data = *m.data;
    const Vec3 b{c.x + d.x * length, c.y + d.y * length, c.z + d.z * length};
    const Vec3 lo{std::min(c.x, b.x) - e.x, std::min(c.y, b.y) - e.y, std::min(c.z, b.z) - e.z};
    const Vec3 hi{std::max(c.x, b.x) + e.x, std::max(c.y, b.y) + e.y, std::max(c.z, b.z) + e.z};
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
        fn(k);
    }
}

// The common body of 0x8C5230 and 0x8C5D10: `B` the swept side (a point or a segment), `lead`
// its leading point, `c` / `e` the centre and half extents of the shape's box at the start
template <class B>
bool sweepMesh(const ShapeMesh& m, Vec3 dir, f32 length, Vec3 c, Vec3 e, const B& b, V4 lead, f32 radius,
               const QueryRecord& q, ShapeHits* hits) {
    const MeshData& data = *m.data;
    const Vec3 s = m.scale;  // (1, 1, 1) without the shape
    const f32 dx = dir.x, dy = dir.y, dz = dir.z;
    // the leading point's projection and the radius ((x·dx + y·dy) + z·dz) + r
    const f32 base = ((lead.x * dx + lead.y * dy) + lead.z * dz) + radius;
    auto project = [&](Vec3 v) { return ((s.x * v.x) * dx + (v.y * s.y) * dy) + (v.z * s.z) * dz; };
    std::vector<Keyed> keyed;
    sweptCandidates(m, c, dir, length, e, [&](u32 k) {
        const auto& t = data.triangles()[k];
        f32 least = project(data.points()[t[0]]);
        const f32 p1 = project(data.points()[t[1]]);
        const f32 p2 = project(data.points()[t[2]]);
        if (!(p1 - least >= 0.0f)) least = p1;
        if (!(p2 - least >= 0.0f)) least = p2;
        const f32 key = least - base;
        // the binary search (0x8C5673): past a greater key, before a smaller one; an equal (or
        // unordered) key goes where the search meets it
        i32 hi = i32(keyed.size()), lo = -1;
        u32 at = u32(hi);
        if (hi != 0) {
            for (;;) {
                const i32 mid = (hi + lo) >> 1;
                const f32 v = keyed[size_t(mid)].key;
                if (v > key) {
                    hi = mid;
                } else if (key > v) {
                    lo = mid;
                } else {
                    hi = mid;
                    break;
                }
                if (hi == lo + 1) break;
            }
            at = u32(hi);
        }
        keyed.insert(keyed.begin() + at, Keyed{u16(k), key});
    });
    const V4 vB{length * dx, length * dy, dz * length, 0.0f};
    const bool perTriangle = !m.triangleMaterial.empty();
    const Material* material = m.hitMaterial();
    f32 best = std::bit_cast<f32>(0x7F7FFFFFu);  // 0xD25114: the nearest hit's distance
    f32 bestT = 1.0f;
    u32 bestTriangle = 0xFFFF;
    Vec3 bestPoint, bestNormal;
    bool any = false;
    for (const Keyed& kd : keyed) {
        if (kd.key > best) break;
        const u32 k = kd.triangle;
        if (perTriangle) {
            // 0x8C581E: the triangle's own material against the record's materials' masks
            const Material* tm = m.materialOf(k);
            if (!tm) tm = &Material::defaultMaterial();
            if ((q.materialAny & tm->queriesFlags) == 0 || (q.materialAll & tm->queriesFlags) != q.materialAll) continue;
        }
        const auto& t = data.triangles()[k];
        const Vec3 a = data.points()[t[0]], bb = data.points()[t[1]], cc = data.points()[t[2]];
        const V4 v0{a.x * s.x, a.y * s.y, a.z * s.z, 0.0f};
        const V4 v1{s.x * bb.x, bb.y * s.y, bb.z * s.z, 0.0f};
        const V4 v2{cc.x * s.x, cc.y * s.y, cc.z * s.z, 0.0f};
        // facing the sweep: ((n.x·dx + n.y·dy) + n.z·dz) at most 0 (a NaN passes), n = e1 × e2
        const f32 e1x = v1.x - v0.x, e1y = v1.y - v0.y, e1z = v1.z - v0.z;
        const f32 e2x = v2.x - v0.x, e2y = v2.y - v0.y, e2z = v2.z - v0.z;
        const f32 nx = e1y * e2z - e1z * e2y;
        const f32 ny = e1z * e2x - e1x * e2z;
        const f32 nz = e1x * e2y - e1y * e2x;
        if ((nx * dx + ny * dy) + nz * dz > 0.0f) continue;
        const gjk::TriangleSide tri{{v0, v1, v2}};
        AdvanceOut out;
        if (!conservativeAdvance(tri, 0.0f, V4{}, b, radius, vB, true, 32, out)) continue;
        any = true;
        if (!(bestT > out.t)) continue;
        bestPoint = out.onA;
        bestNormal = out.normal;
        best = length * out.t;
        bestTriangle = k;
        bestT = out.t;
        if (perTriangle) material = m.materialOf(k) ? m.materialOf(k) : &Material::defaultMaterial();
    }
    if (any && hits) {
        ShapeHit h;
        h.point = bestPoint;
        h.normal = bestNormal;
        h.distance = length * bestT;
        h.material = material;
        h.subIndex = bestTriangle == 0xFFFF ? 0xFFFFu : data.originalIndex(bestTriangle);
        hits->push_back(h);
    }
    return any;
}

}  // namespace

bool sweepSphereMesh(const QueryRecord& q, const ShapeMesh& m, V4 centre, f32 radius, ShapeHits* hits) {
    // 0x8C5230: the sphere's box' half extents max − (max + min) × 0.5
    const SphereDescriptor& d = q.sphere;
    const Vec3 e{d.boxMax.x - (d.boxMax.x + d.boxMin.x) * 0.5f, d.boxMax.y - (d.boxMax.y + d.boxMin.y) * 0.5f,
                 d.boxMax.z - (d.boxMax.z + d.boxMin.z) * 0.5f};
    const gjk::PointSide b{centre};
    return sweepMesh(m, d.dir, d.length, d.centre, e, b, centre, radius, q, hits);
}

bool sweepCapsuleMesh(const QueryRecord& q, const ShapeMesh& m, V4 p0, V4 p1, f32 radius, ShapeHits* hits) {
    // 0x8C5D10: the leading end the one further along the direction ((p1 − p0) · d, the packed
    // products summed (y + x) + z: p1 when above 0, else p0)
    const CapsuleDescriptor& d = q.capsule;
    const Vec3 e{d.boxMax.x - (d.boxMax.x + d.boxMin.x) * 0.5f, d.boxMax.y - (d.boxMax.y + d.boxMin.y) * 0.5f,
                 d.boxMax.z - (d.boxMax.z + d.boxMin.z) * 0.5f};
    const V4 dm{d.dir.x, d.dir.y, d.dir.z, 0.0f};
    const V4 pr = (p1 - p0) * dm;
    const V4 sum = (pr.yyyy() + pr.xxxx()) + pr.zzzz();
    const V4 lead = 0.0f < sum.x ? p1 : p0;
    const gjk::SegmentSide b{p0, p1};
    return sweepMesh(m, d.dir, d.length, d.centre, e, b, lead, radius, q, hits);
}

}  // namespace mot
