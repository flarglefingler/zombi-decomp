#include "mot/shapes/shape_sphere.h"

namespace mot {

Aabb ShapeSphere::aabb(const Transform& w) const {
    // 0x8EF400: the centre ± the radius
    return {{w.t.x - radius, w.t.y - radius, w.t.z - radius}, {w.t.x + radius, w.t.y + radius, w.t.z + radius}};
}

f32 ShapeSphere::volume() const {
    // 0x879F60: (r·r)·(r·4.1887903)
    return (radius * radius) * (radius * 4.1887903f);
}

Matrix3 ShapeSphere::unitInertia() const {
    // 0x879BB0: V·((r·r)·0.4) on the diagonal
    const f32 i = volume() * ((radius * radius) * 0.4f);
    return {{{i, 0, 0}, {0, i, 0}, {0, 0, i}}};
}

}  // namespace mot
