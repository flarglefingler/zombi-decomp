#include "MotionLibrary/Shapes/shape_mesh.h"

#include <cmath>

namespace LyN::MotionLibrary {

Aabb ShapeMesh::aabb(const Transform& w) const {
    // 0x8F38B0: the mesh's box (its minimum and size, scaled) turned into the world: half extents
    // (scale·size)·0.5, its centre min·scale + half through the transform, the extents
    // (|X_i|·hx + |Y_i|·hy) + |Z_i|·hz
    const Vec3 size = data->boundsSize(), lo = data->boundsMin();
    const Vec3 h{(scale.x * size.x) * 0.5f, (scale.y * size.y) * 0.5f, (scale.z * size.z) * 0.5f};
    const Vec3 c{lo.x * scale.x + h.x, lo.y * scale.y + h.y, lo.z * scale.z + h.z};
    const Vec3 e{(std::fabs(w.x.x) * h.x + std::fabs(w.y.x) * h.y) + std::fabs(w.z.x) * h.z,
                 (std::fabs(w.x.y) * h.x + std::fabs(w.y.y) * h.y) + std::fabs(w.z.y) * h.z,
                 (std::fabs(w.x.z) * h.x + std::fabs(w.y.z) * h.y) + std::fabs(w.z.z) * h.z};
    const Vec3 cw = w.apply(c);

    return {cw - e, cw + e};
}

}  // namespace LyN::MotionLibrary
