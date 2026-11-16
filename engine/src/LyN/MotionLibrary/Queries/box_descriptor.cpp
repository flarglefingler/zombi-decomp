#include "MotionLibrary/Queries/box_descriptor.h"

#include <cmath>

namespace LyN::MotionLibrary {

namespace {

// 0x87CD10's tail (0x8E1690 ends with the same): the AABB from the axes, the centre and the half extents
void setAabb(BoxDescriptor& d) {
    const Vec3 ax = {std::fabs(d.x.x), std::fabs(d.x.y), std::fabs(d.x.z)};
    const Vec3 ay = {std::fabs(d.y.x), std::fabs(d.y.y), std::fabs(d.y.z)};
    const Vec3 az = {std::fabs(d.z.x), std::fabs(d.z.y), std::fabs(d.z.z)};
    const Vec3& he = d.halfExtents;

    // z + (x + y), each product |axis_j.i| · he_j
    const Vec3 e = {(az.x * he.z) + ((ax.x * he.x) + (ay.x * he.y)), (az.y * he.z) + ((ax.y * he.x) + (ay.y * he.y)),
                    (az.z * he.z) + ((ax.z * he.x) + (ay.z * he.y))};
    d.boxMin = {d.centre.x - e.x, d.centre.y - e.y, d.centre.z - e.z};
    d.boxMax = {d.centre.x + e.x, d.centre.y + e.y, d.centre.z + e.z};
}

}  // namespace

BoxDescriptor boxDescriptor(const Transform& frame, Vec3 halfExtents, Vec3 dir, f32 length) {
    BoxDescriptor d;
    d.dir = dir;
    d.length = length;
    d.x = frame.x;
    d.y = frame.y;
    d.z = frame.z;
    d.centre = frame.t;
    d.halfExtents = halfExtents;
    setAabb(d);

    return d;
}

BoxDescriptor boxDescriptorIn(const BoxDescriptor& d, const Transform& f) {
    // the inverse translation: each row of f dotted with f.t, negated
    const Vec3 ft = f.rotateInverse(f.t);
    const Vec3 back = {-ft.x, -ft.y, -ft.z};
    BoxDescriptor r;
    const Vec3 c = f.rotateInverse(d.centre);

    r.centre = {c.x + back.x, c.y + back.y, c.z + back.z};
    r.dir = f.rotateInverse(d.dir);
    r.length = d.length;
    r.x = f.rotateInverse(d.x);
    r.y = f.rotateInverse(d.y);
    r.z = f.rotateInverse(d.z);
    r.halfExtents = d.halfExtents;
    setAabb(r);

    return r;
}

}  // namespace LyN::MotionLibrary
