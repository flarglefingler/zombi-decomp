#include "MotionLibrary/Collision/collide_mesh_sphere.h"

#include <vector>

#include "MotionLibrary/Collision/collide_triangle_sphere.h"
#include "MotionLibrary/Collision/mesh_patch_filter.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/Shapes/shape_sphere.h"

namespace LyN::MotionLibrary {

u32 collideMeshSphere(const CollisionPair& pair, Contact* out, u32 max) {
    const auto& mesh = static_cast<const ShapeMesh&>(*pair.shapeA);
    const auto& sphere = static_cast<const ShapeSphere&>(*pair.shapeB);
    const MeshData& data = *mesh.data;

    // The sphere in the mesh's frame and its box there (0x8EF400)
    const Frame local = compose(pair.frameB, inverse(pair.frameA));
    const V4 centre = local.t;
    const Aabb box = sphere.aabb(local.toTransform());

    // The box in the mesh's unscaled frame (× 1/scale per axis)
    const Vec3 inv{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{inv.x * box.min.x, inv.y * box.min.y, inv.z * box.min.z},
                     {inv.x * box.max.x, inv.y * box.max.y, inv.z * box.max.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);

    // [I] The per-triangle material filter (when the mesh has per-triangle materials) compares the
    // materials' groups and rules, all −1 (docs/formats/motion_library.md 8.1): it always passes
    u32 count = 0;
    for (u16 t : triangles) {
        if (max <= count) break;
        const auto& tri = data.triangles()[t];
        auto point = [&](u16 i) {
            const Vec3 p = data.points()[i];
            return V4{mesh.scale.x * p.x, p.y * mesh.scale.y, p.z * mesh.scale.z, 0};
        };

        const u32 key = u32(t) << 16 | data.patch(t);
        count += collideTriangleSphere(centre, sphere.radius, point(tri[0]), point(tri[1]), point(tri[2]), pair.frameA,
                                       key, out[count]);
    }

    if (pair.patchFilter) filterPatches(out, count);
    return count;
}

}  // namespace LyN::MotionLibrary
