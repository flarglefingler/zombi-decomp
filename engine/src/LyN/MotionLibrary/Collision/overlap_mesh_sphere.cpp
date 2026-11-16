#include "MotionLibrary/Collision/overlap_mesh_sphere.h"

#include <vector>

#include "MotionLibrary/Collision/closest_point_triangle.h"
#include "MotionLibrary/Shapes/shape_mesh.h"
#include "MotionLibrary/Shapes/shape_sphere.h"

namespace LyN::MotionLibrary {

bool overlapMeshSphere(const CollisionPair& pair, const MeshOverlapFilter& filter) {
    const auto& mesh = static_cast<const ShapeMesh&>(*pair.shapeA);
    const auto& sphere = static_cast<const ShapeSphere&>(*pair.shapeB);
    const MeshData& data = *mesh.data;

    // The pair's frames with their w lanes cleared (ANDPS 0xDB5B20, 0x91CF46 to 0x91CFC5)
    const Frame frameA = masked(pair.frameA);
    const Frame frameB = masked(pair.frameB);

    // 0x91CFFC to 0x91D0F7: the sphere in the mesh's frame (0x8E1E30 for the inverse, 0x88C560 for
    // the rotation, the centre ((r0·x + t) + r1·y) + r2·z), its box (the shape's vt+8) divided by
    // the mesh's scale (1 / scale, DIVSS 0xD250C0)
    const Frame local = compose(frameB, inverse(frameA));
    const V4 centre = local.t;
    const Aabb bounds = sphere.aabb(local.toTransform());
    const Vec3 inverseScale{1.0f / mesh.scale.x, 1.0f / mesh.scale.y, 1.0f / mesh.scale.z};
    const Aabb query{{bounds.min.x * inverseScale.x, bounds.min.y * inverseScale.y, bounds.min.z * inverseScale.z},
                     {bounds.max.x * inverseScale.x, bounds.max.y * inverseScale.y, bounds.max.z * inverseScale.z}};
    std::vector<u16> triangles;

    data.query(query, triangles);  // 0x886F40

    // The radius squared (MULPS 0x91CFE2)
    const f32 radiusSquared = sphere.radius * sphere.radius;
    const bool perTriangleMaterials = !mesh.triangleMaterial.empty();  // +0x28 (0x91D2A0)

    for (u16 t : triangles) {
        if (perTriangleMaterials) {
            // The triangle's material (the table's byte at its index, else the shape's own) against
            // the filter: vt+8's query masks (0x91F234 to 0x91F25F, 0x91D2A4 to 0x91D2DB) or vt+4's
            // groups and rules (overlap_mesh_filter.h)
            const Material* material = mesh.materialOf(t);
            if (!filter.admits(material ? *material : Material::defaultMaterial(), *pair.shapeB)) continue;
        }

        // 0x91D2DF to 0x91D3E5: the triangle's three points (the index array +0x24 at 3t + k), each
        // scaled, the w lane cleared; they stay in the mesh's frame
        auto point = [&](u32 k) {
            const Vec3 p = data.points()[data.index(u32(t) * 3u + k)];
            return V4{mesh.scale.x * p.x, mesh.scale.y * p.y, mesh.scale.z * p.z, 0};
        };

        const V4 nearest = closestPointOnTriangle(centre, point(0), point(1), point(2));  // 0x8CB7D0

        // 0x91D411 to 0x91D448: the centre less the point, squared and summed (y² + x²) + z², against
        // the radius squared (CMPLEPS)
        const V4 d = centre - nearest;
        if (dot3(d, d) <= radiusSquared) return true;
    }

    return false;
}

}  // namespace LyN::MotionLibrary
