#include "MotionLibrary/Collision/collide_mesh_hull.h"

#include <utility>
#include <vector>

#include "MotionLibrary/Collision/collide_triangle_hull.h"
#include "MotionLibrary/Collision/mesh_patch_filter.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"
#include "MotionLibrary/Shapes/shape_mesh.h"

namespace LyN::MotionLibrary {

u32 collideMeshHull(const CollisionPair& pair, Contact* out, u32 max) {
    const auto& mesh = static_cast<const ShapeMesh&>(*pair.shapeA);
    const auto& hull = static_cast<const ShapeConvex&>(*pair.shapeB);
    const MeshData& data = *mesh.data;

    // 0x923B10: the frames' w lanes masked
    const Frame fa = masked(pair.frameA), fb = masked(pair.frameB);
    const Frame local = compose(fb, inverse(fa));
    const Aabb bounds = hull.aabb(local.toTransform());
    const Vec3 inv{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{bounds.min.x * inv.x, bounds.min.y * inv.y, bounds.min.z * inv.z},
                     {bounds.max.x * inv.x, bounds.max.y * inv.y, bounds.max.z * inv.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);

    // [I] The per-triangle material filter always passes (as in 0x91B920)
    u32 count = 0;
    for (u16 t : triangles) {
        // 0x923F30: 3 × t in 32 bits
        const u32 first = u32(t) * 3u;
        auto point = [&](u32 k) {
            const Vec3 p = data.points()[data.index(first + k)];
            return fa.apply(V4{p.x * mesh.scale.x, p.y * mesh.scale.y, p.z * mesh.scale.z, 0}).xyz();
        };

        const u32 n = collideTriangleHull(hull.polytope(), fb, point(0), point(1), point(2), out + count, max - count,
                                          pair.patchFilter, pair.edgeAxes);
        for (u32 i = 0; i < n; i++) {
            Contact& c = out[count + i];
            std::swap(c.pointA, c.pointB);
            c.normal = {-c.normal.x, -c.normal.y, -c.normal.z};
            c.key = u32(t) << 16 | data.patch(t);
        }

        count += n;
    }

    if (pair.patchFilter) filterPatches(out, count);
    return count;
}

}  // namespace LyN::MotionLibrary
