#include "MotionLibrary/Shapes/Shapes.h"

#include <cmath>

#include "MotionLibrary/Shapes/Convex/ConvexPolytope.h"
#include "MotionLibrary/RigidBody.h"

// Shapes (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   ShapeConvex.cpp                   (no class of its own)
//   shape_box.cpp                     (no class of its own)
//   shape_capsule.cpp                 (no class of its own)
//   shape_sphere.cpp                  (no class of its own)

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

Aabb ShapeBox::aabb(const Transform& w) const {
    // 0x8ED420: per world axis (|X_i|·hx + |Y_i|·hy) + |Z_i|·hz round the centre
    const Vec3& h = halfExtents;
    const Vec3 e{(std::fabs(w.x.x) * h.x + std::fabs(w.y.x) * h.y) + std::fabs(w.z.x) * h.z,
                 (std::fabs(w.x.y) * h.x + std::fabs(w.y.y) * h.y) + std::fabs(w.z.y) * h.z,
                 (std::fabs(w.x.z) * h.x + std::fabs(w.y.z) * h.y) + std::fabs(w.z.z) * h.z};

    return {w.t - e, w.t + e};
}

void setBoxHalfExtents(Body& body, u32 entry, Vec3 halfExtents) {
    // 0x87A510
    static_cast<ShapeBox&>(*body.entries()[entry].shape).halfExtents = halfExtents;
    if (body.kind() == Body::kRigid) static_cast<RigidBody&>(body).keyframedMassProperties();
    body.changed();
}

bool ShapeBox::containsPoint(Vec3 p) const {
    // 0x879560: |x| − hx, |y| − hy and |z| − hz each not above 0 (COMISS, JC: a NaN compares unordered, outside)
    return std::fabs(p.x) - halfExtents.x <= 0.0f && std::fabs(p.y) - halfExtents.y <= 0.0f &&
           std::fabs(p.z) - halfExtents.z <= 0.0f;
}

f32 ShapeBox::volume() const {
    // 0x879EF0: ((hx·8)·hy)·hz
    return ((halfExtents.x * 8.0f) * halfExtents.y) * halfExtents.z;
}

Matrix3 ShapeBox::unitInertia() const {
    // 0x8799B0: c = V·0.33333334; (hz² + hy²)·c, (hz² + hx²)·c, (hy² + hx²)·c
    const f32 x2 = halfExtents.x * halfExtents.x, y2 = halfExtents.y * halfExtents.y,
              z2 = halfExtents.z * halfExtents.z;
    const f32 c = volume() * 0.33333334f;

    return {{{(z2 + y2) * c, 0, 0}, {0, (z2 + x2) * c, 0}, {0, 0, (y2 + x2) * c}}};
}

V4 ShapeBox::support(V4 dir) const {
    // 0x879CA0: each half extent (w masked) negated where the direction's component is below 0
    // (CMPLTPS, ANDPS / ANDNPS / ORPS)
    const V4 h = V4::from(halfExtents);
    return {dir.x < 0.0f ? -h.x : h.x, dir.y < 0.0f ? -h.y : h.y, dir.z < 0.0f ? -h.z : h.z, dir.w < 0.0f ? -h.w : h.w};
}

void setCapsuleHalfLength(Body& body, u32 entry, f32 halfLength) {
    // 0x87A5B0
    static_cast<ShapeCapsule&>(*body.entries()[entry].shape).halfLength = halfLength;
    if (body.kind() == Body::kRigid) static_cast<RigidBody&>(body).keyframedMassProperties();
    body.changed();
}

Aabb ShapeCapsule::aabb(const Transform& w) const {
    // 0x8EE4A0: per world axis |Y_i·l| + r round the centre
    const Vec3 e{std::fabs(w.y.x * halfLength) + radius, std::fabs(w.y.y * halfLength) + radius,
                 std::fabs(w.y.z * halfLength) + radius};
    return {w.t - e, w.t + e};
}

f32 ShapeCapsule::volume() const {
    // 0x879F20: (l·6.2831855 + r·4.1887903)·(r·r)
    return (halfLength * 6.2831855f + radius * 4.1887903f) * (radius * radius);
}

Matrix3 ShapeCapsule::unitInertia() const {
    // 0x879A60: the volume split between the sphere and the cylinder by 4r : 3L (L = 2l), each
    // part's inertia about the centre (the operation order of the assembly)
    const f32 r = radius, L = halfLength * 2.0f;
    const f32 r2 = r * r, L2 = L * L;
    const f32 V = volume();
    const f32 inv = 1.0f / (L * 3.0f + r * 4.0f);
    const f32 mSphere = ((V * 4.0f) * r) * inv;
    const f32 mCylinder = ((V * 3.0f) * L) * inv;
    const f32 ixx =
        (((r * 0.375f) * L + r2 * 0.4f) + L2 * 0.25f) * mSphere + (L2 * 0.083333336f + r2 * 0.25f) * mCylinder;
    const f32 iyy = (mSphere * 0.4f + mCylinder * 0.5f) * r2;

    return {{{ixx, 0, 0}, {0, iyy, 0}, {0, 0, ixx}}};
}

V4 ShapeCapsule::support(V4 dir) const {
    // 0x879D70: the direction scaled to the radius, (r / |d|) × d (no test for a zero direction),
    // then the half length added along Y, its sign the direction's Y's (−h when d.y < 0)
    const V4 n = dir * (V4::splat(radius) / sqrt4(dot4(dir, dir)));
    const f32 h = dir.y < 0.0f ? -halfLength : halfLength;

    return {n.x, h + n.y, n.z, n.w};
}

void setSphereRadius(Body& body, u32 entry, f32 radius) {
    // 0x87A5B0 (as setCapsuleHalfLength)
    static_cast<ShapeSphere&>(*body.entries()[entry].shape).radius = radius;
    if (body.kind() == Body::kRigid) static_cast<RigidBody&>(body).keyframedMassProperties();
    body.changed();
}

bool ShapeSphere::containsPoint(Vec3 p) const {
    // 0x8796E0: r·r against (x·x + y·y) + z·z (COMISS, SETNC: not below it; a NaN compares unordered, outside)
    const f32 sum = (p.x * p.x + p.y * p.y) + p.z * p.z;
    return radius * radius >= sum;
}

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

V4 ShapeSphere::support(V4 dir) const {
    // 0x879E80: the direction scaled to the radius, (r / |d|) × d, when |d| > 0 (its lanes x, y,
    // z); else (r, 0, 0)
    const V4 len = sqrt4(dot4(dir, dir));
    if (0.0f < len.x && 0.0f < len.y && 0.0f < len.z) return dir * (V4::splat(radius) / len);

    return {radius, 0, 0, 0};
}

}  // namespace LyN::MotionLibrary
