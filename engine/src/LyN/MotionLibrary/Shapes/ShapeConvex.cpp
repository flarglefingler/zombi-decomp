#include "MotionLibrary/Shapes/ShapeConvex.h"

#include <cmath>

#include "MotionLibrary/Shapes/Convex/mass_properties.h"
#include "MotionLibrary/Shapes/Convex/point_box.h"

namespace LyN::MotionLibrary {

std::unique_ptr<ShapeConvex> ShapeConvex::build(const Vec3* source, u32 count, f32 tolerance, i32* error) {
    // 0x881980: quickhull on a copy of the points (12 bytes each); on failure no shape
    std::vector<Vec3> vertices;
    std::vector<HullTriangle> hull;
    const i32 result = quickHull(source, count, tolerance, vertices, hull);

    if (error) *error = result;
    if (result != 0) return nullptr;
    std::unique_ptr<ShapeConvex> s(new ShapeConvex());

    // 0x8F7B40 -> 0x8F5D10: the vertices (a buffer of count + 1) and the triangles (their index
    // count a u16, over 3) copied, the vertices' box, the polytope (0x917500); then the face
    // planes (0x8F9300)
    const u16 vertexCount = u16(vertices.size());
    const u16 indexCount = u16(hull.size() * 3);
    const u16 triangleCount = u16(indexCount / 3);

    s->points.assign(vertices.begin(), vertices.begin() + vertexCount);
    s->triangles.assign(hull.begin(), hull.begin() + triangleCount);
    pointBox(s->points.data(), vertexCount, s->box.min, s->box.max);
    s->polytope_ = ConvexPolytope(vertices.data(), vertexCount, hull.data(), triangleCount);
    s->facePlanes = distinctFacePlanes(vertices.data(), hull.data(), indexCount);

    // 0x8FA840(1): the vertices' average (0x8F87B0), the diameter (0x8F8970), the support map
    // (0x8F8A30 ... 0x8FA0A0), the volume, centre and inertia (0x8F8C30); its scratch (the
    // triangles' normals, the vertices' triangle lists, the cells' lists) freed by 0x8FA480
    s->average = vertexAverage(s->points.data(), vertexCount);
    s->diameter = vertexDiameter(s->points.data(), vertexCount);
    s->supportMap.build(s->points.data(), vertexCount, s->triangles.data(), u32(s->triangles.size()), s->average);
    const HullMass mass = hullMass(s->points.data(), s->triangles.data(), u32(s->triangles.size()), s->average);
    s->volume_ = mass.volume;
    s->centre_ = mass.centre;
    s->inertia_ = mass.inertia;

    return s;
}

Aabb ShapeConvex::aabb(const Transform& w) const {
    // 0x8F6450: the local box's centre through the transform, its half extents by the rotation's
    // absolute values (per world axis (|X_i|·hx + |Y_i|·hy) + |Z_i|·hz)
    const Vec3 c{(box.max.x + box.min.x) * 0.5f, (box.min.y + box.max.y) * 0.5f, (box.min.z + box.max.z) * 0.5f};
    const Vec3 h{box.max.x - c.x, box.max.y - c.y, box.max.z - c.z};
    const Vec3 e{(std::fabs(w.x.x) * h.x + std::fabs(w.y.x) * h.y) + std::fabs(w.z.x) * h.z,
                 (std::fabs(w.x.y) * h.x + std::fabs(w.y.y) * h.y) + std::fabs(w.z.y) * h.z,
                 (std::fabs(w.x.z) * h.x + std::fabs(w.y.z) * h.y) + std::fabs(w.z.z) * h.z};
    const Vec3 p = w.apply(c);

    return {p - e, p + e};
}

Vec3 ShapeConvex::supportPoint(Vec3 direction) const {
    // 0x8F66B0
    return points[supportMap.support(points.data(), u32(points.size()), direction)];
}

}  // namespace LyN::MotionLibrary
