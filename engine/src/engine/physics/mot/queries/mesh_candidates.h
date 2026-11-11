#pragma once

#include <algorithm>

#include "mot/math.h"
#include "mot/shapes/shape_mesh.h"

// The triangles of a mesh a cast may meet: the sweeps' (0x8C5230, 0x8C5D10, 0x8C3250, 0x8C3BF0) and
// the contact queries' (0x8C1E70, 0x8C22E0), which ask the mesh's tree (0x886F60) the same way.
namespace mot {

// [I] The mesh's tree isn't built (docs/deviations.md T52): the triangles whose box, scaled and
// widened by a margin, meets the swept box (the segment from `c` along `d` × `length`, widened by
// `e`), in index order; the tree's walk gives a superset in its own order, which only equal keys
// (and the contact queries' limit on their contacts) show
template <class Fn>
inline void sweptCandidates(const ShapeMesh& m, Vec3 c, Vec3 d, f32 length, Vec3 e, Fn&& fn) {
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

}  // namespace mot
