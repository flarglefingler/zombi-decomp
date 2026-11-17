#include "MotionLibrary/Shapes/Shapes.h"

#include <cmath>

#include "MotionLibrary/Shapes/Convex/ConvexPolytope.h"
#include "MotionLibrary/RigidBody.h"

// Shapes (source): the code of the library's shapes, one part per shape.
//   ShapeConvex   building a convex hull from a .geo's points (quickhull, then the mass properties and the
//                 support map), its box and its support point.
//   ShapeBox,
//   ShapeCapsule,
//   ShapeSphere   the primitives' box in the world, volume, unit inertia, support point and point-inside test, and
//                 the engine's setters of a shape's size (0x87A510, 0x87A5B0).
// The shapes' ray casts are in Queries/Rays.cpp.
// Was: ShapeConvex.cpp, shape_box.cpp, shape_capsule.cpp, shape_sphere.cpp.
// Specified in docs/formats/motion_library.md 8.1.

namespace LyN::MotionLibrary {

namespace {

constexpr i32 kIndicesPerTriangle = 3;  // a hull triangle's point indices (0x8F7B40: the index count over 3)

constexpr f32 kTwoPi = 6.2831855f;         // 2 pi: the capsule's cylinder part of its volume (0x879F20)
constexpr f32 kFourThirdsPi = 4.1887903f;  // 4/3 pi: the sphere's volume per radius cubed (0x879F60, 0x879F20)
constexpr f32 kOneThird = 0.33333334f;     // the box's inertia factor (0x8799B0)
constexpr f32 kOneTwelfth = 0.083333336f;  // the cylinder's inertia factor along its length (0x879A60)
constexpr f32 kThreeEighths = 0.375f;      // the hemisphere's centre of mass offset factor (0x879A60)
constexpr f32 kTwoFifths = 0.4f;           // the solid sphere's inertia factor (0x879BB0, 0x879A60)

}  // namespace

std::unique_ptr<ShapeConvex> ShapeConvex::build(const Vec3* sourcePoints, u32 count, f32 tolerance, i32* error) {
    // 0x881980: quickhull on a copy of the points (12 bytes each); on failure no shape
    std::vector<Vec3> vertices;
    std::vector<HullTriangle> hullTriangles;
    const i32 status = quickHull(sourcePoints, count, tolerance, vertices, hullTriangles);

    if (error) *error = status;
    if (status != 0) return nullptr;
    std::unique_ptr<ShapeConvex> shape(new ShapeConvex());

    // 0x8F7B40 -> 0x8F5D10: the vertices (a buffer of count + 1) and the triangles (their index
    // count a u16, over 3) copied, the vertices' box, the polytope (0x917500); then the face
    // planes (0x8F9300)
    const u16 vertexCount = u16(vertices.size());
    const u16 indexCount = u16(hullTriangles.size() * kIndicesPerTriangle);
    const u16 triangleCount = u16(indexCount / kIndicesPerTriangle);

    shape->points.assign(vertices.begin(), vertices.begin() + vertexCount);
    shape->triangles.assign(hullTriangles.begin(), hullTriangles.begin() + triangleCount);
    pointBox(shape->points.data(), vertexCount, shape->box.min, shape->box.max);
    shape->polytope_ = ConvexPolytope(vertices.data(), vertexCount, hullTriangles.data(), triangleCount);
    shape->facePlanes = distinctFacePlanes(vertices.data(), hullTriangles.data(), indexCount);

    // 0x8FA840(1): the vertices' average (0x8F87B0), the diameter (0x8F8970), the support map
    // (0x8F8A30 ... 0x8FA0A0), the volume, centre and inertia (0x8F8C30); its scratch (the
    // triangles' normals, the vertices' triangle lists, the cells' lists) freed by 0x8FA480
    shape->average = vertexAverage(shape->points.data(), vertexCount);
    shape->diameter = vertexDiameter(shape->points.data(), vertexCount);
    shape->supportMap.build(shape->points.data(), vertexCount, shape->triangles.data(), u32(shape->triangles.size()),
                            shape->average);
    const HullMass mass =
        hullMass(shape->points.data(), shape->triangles.data(), u32(shape->triangles.size()), shape->average);
    shape->volume_ = mass.volume;
    shape->centre_ = mass.centre;
    shape->inertia_ = mass.inertia;

    return shape;
}

Aabb ShapeConvex::aabb(const Transform& world) const {
    // 0x8F6450: the local box's centre through the transform, its half extents by the rotation's
    // absolute values (per world axis (|X_i|·hx + |Y_i|·hy) + |Z_i|·hz)
    const Vec3 centre{(box.max.x + box.min.x) * 0.5f, (box.min.y + box.max.y) * 0.5f, (box.min.z + box.max.z) * 0.5f};
    const Vec3 half{box.max.x - centre.x, box.max.y - centre.y, box.max.z - centre.z};
    const Vec3 extents{(std::fabs(world.x.x) * half.x + std::fabs(world.y.x) * half.y) + std::fabs(world.z.x) * half.z,
                       (std::fabs(world.x.y) * half.x + std::fabs(world.y.y) * half.y) + std::fabs(world.z.y) * half.z,
                       (std::fabs(world.x.z) * half.x + std::fabs(world.y.z) * half.y) + std::fabs(world.z.z) * half.z};
    const Vec3 worldCentre = world.apply(centre);

    return {worldCentre - extents, worldCentre + extents};
}

Vec3 ShapeConvex::supportPoint(Vec3 direction) const {
    // 0x8F66B0
    return points[supportMap.support(points.data(), u32(points.size()), direction)];
}

Aabb ShapeBox::aabb(const Transform& world) const {
    // 0x8ED420: per world axis (|X_i|·hx + |Y_i|·hy) + |Z_i|·hz round the centre
    const Vec3& half = halfExtents;
    const Vec3 extents{(std::fabs(world.x.x) * half.x + std::fabs(world.y.x) * half.y) + std::fabs(world.z.x) * half.z,
                       (std::fabs(world.x.y) * half.x + std::fabs(world.y.y) * half.y) + std::fabs(world.z.y) * half.z,
                       (std::fabs(world.x.z) * half.x + std::fabs(world.y.z) * half.y) + std::fabs(world.z.z) * half.z};

    return {world.t - extents, world.t + extents};
}

void setBoxHalfExtents(Body& body, u32 entry, Vec3 halfExtents) {
    // 0x87A510
    static_cast<ShapeBox&>(*body.entries()[entry].shape).halfExtents = halfExtents;
    if (body.kind() == Body::kRigid) static_cast<RigidBody&>(body).keyframedMassProperties();
    body.changed();
}

bool ShapeBox::containsPoint(Vec3 point) const {
    // 0x879560: |x| − hx, |y| − hy and |z| − hz each not above 0 (COMISS, JC: a NaN compares unordered, outside)
    return std::fabs(point.x) - halfExtents.x <= 0.0f && std::fabs(point.y) - halfExtents.y <= 0.0f &&
           std::fabs(point.z) - halfExtents.z <= 0.0f;
}

f32 ShapeBox::volume() const {
    // 0x879EF0: ((hx·8)·hy)·hz
    return ((halfExtents.x * 8.0f) * halfExtents.y) * halfExtents.z;
}

Matrix3 ShapeBox::unitInertia() const {
    // 0x8799B0: c = V·0.33333334; (hz² + hy²)·c, (hz² + hx²)·c, (hy² + hx²)·c
    const f32 xSquared = halfExtents.x * halfExtents.x;
    const f32 ySquared = halfExtents.y * halfExtents.y;
    const f32 zSquared = halfExtents.z * halfExtents.z;
    const f32 volumeThird = volume() * kOneThird;

    return {{{(zSquared + ySquared) * volumeThird, 0, 0},
             {0, (zSquared + xSquared) * volumeThird, 0},
             {0, 0, (ySquared + xSquared) * volumeThird}}};
}

V4 ShapeBox::support(V4 dir) const {
    // 0x879CA0: each half extent (w masked) negated where the direction's component is below 0
    // (CMPLTPS, ANDPS / ANDNPS / ORPS)
    const V4 half = V4::from(halfExtents);
    return {dir.x < 0.0f ? -half.x : half.x, dir.y < 0.0f ? -half.y : half.y, dir.z < 0.0f ? -half.z : half.z,
            dir.w < 0.0f ? -half.w : half.w};
}

void setCapsuleHalfLength(Body& body, u32 entry, f32 halfLength) {
    // 0x87A5B0
    static_cast<ShapeCapsule&>(*body.entries()[entry].shape).halfLength = halfLength;
    if (body.kind() == Body::kRigid) static_cast<RigidBody&>(body).keyframedMassProperties();
    body.changed();
}

Aabb ShapeCapsule::aabb(const Transform& world) const {
    // 0x8EE4A0: per world axis |Y_i·l| + r round the centre
    const Vec3 extents{std::fabs(world.y.x * halfLength) + radius, std::fabs(world.y.y * halfLength) + radius,
                       std::fabs(world.y.z * halfLength) + radius};
    return {world.t - extents, world.t + extents};
}

f32 ShapeCapsule::volume() const {
    // 0x879F20: (l·6.2831855 + r·4.1887903)·(r·r)
    return (halfLength * kTwoPi + radius * kFourThirdsPi) * (radius * radius);
}

Matrix3 ShapeCapsule::unitInertia() const {
    // 0x879A60: the volume split between the sphere and the cylinder by 4r : 3L (L = 2l), each
    // part's inertia about the centre (the operation order of the assembly).
    // Legend: r the radius, L the cylinder's length, V the volume; the inertia across the axis is
    // the one about X and Z, the one along it the one about Y (the capsule's axis)
    const f32 capsuleRadius = radius;
    const f32 cylinderLength = halfLength * 2.0f;
    const f32 radiusSquared = capsuleRadius * capsuleRadius;
    const f32 lengthSquared = cylinderLength * cylinderLength;
    const f32 totalVolume = volume();
    const f32 inverseWeights = 1.0f / (cylinderLength * 3.0f + capsuleRadius * 4.0f);
    const f32 sphereMass = ((totalVolume * 4.0f) * capsuleRadius) * inverseWeights;
    const f32 cylinderMass = ((totalVolume * 3.0f) * cylinderLength) * inverseWeights;
    const f32 inertiaAcross =
        (((capsuleRadius * kThreeEighths) * cylinderLength + radiusSquared * kTwoFifths) + lengthSquared * 0.25f) *
            sphereMass +
        (lengthSquared * kOneTwelfth + radiusSquared * 0.25f) * cylinderMass;
    const f32 inertiaAlong = (sphereMass * kTwoFifths + cylinderMass * 0.5f) * radiusSquared;

    return {{{inertiaAcross, 0, 0}, {0, inertiaAlong, 0}, {0, 0, inertiaAcross}}};
}

V4 ShapeCapsule::support(V4 dir) const {
    // 0x879D70: the direction scaled to the radius, (r / |d|) × d (no test for a zero direction),
    // then the half length added along Y, its sign the direction's Y's (−h when d.y < 0)
    const V4 scaledDirection = dir * (V4::splat(radius) / sqrt4(dot4(dir, dir)));
    const f32 signedHalfLength = dir.y < 0.0f ? -halfLength : halfLength;

    return {scaledDirection.x, signedHalfLength + scaledDirection.y, scaledDirection.z, scaledDirection.w};
}

void setSphereRadius(Body& body, u32 entry, f32 radius) {
    // 0x87A5B0 (as setCapsuleHalfLength)
    static_cast<ShapeSphere&>(*body.entries()[entry].shape).radius = radius;
    if (body.kind() == Body::kRigid) static_cast<RigidBody&>(body).keyframedMassProperties();
    body.changed();
}

bool ShapeSphere::containsPoint(Vec3 point) const {
    // 0x8796E0: r·r against (x·x + y·y) + z·z (COMISS, SETNC: not below it; a NaN compares unordered, outside)
    const f32 lengthSquared = (point.x * point.x + point.y * point.y) + point.z * point.z;
    return radius * radius >= lengthSquared;
}

Aabb ShapeSphere::aabb(const Transform& world) const {
    // 0x8EF400: the centre ± the radius
    return {{world.t.x - radius, world.t.y - radius, world.t.z - radius},
            {world.t.x + radius, world.t.y + radius, world.t.z + radius}};
}

f32 ShapeSphere::volume() const {
    // 0x879F60: (r·r)·(r·4.1887903)
    return (radius * radius) * (radius * kFourThirdsPi);
}

Matrix3 ShapeSphere::unitInertia() const {
    // 0x879BB0: V·((r·r)·0.4) on the diagonal
    const f32 inertia = volume() * ((radius * radius) * kTwoFifths);
    return {{{inertia, 0, 0}, {0, inertia, 0}, {0, 0, inertia}}};
}

V4 ShapeSphere::support(V4 dir) const {
    // 0x879E80: the direction scaled to the radius, (r / |d|) × d, when |d| > 0 (its lanes x, y,
    // z); else (r, 0, 0)
    const V4 length = sqrt4(dot4(dir, dir));
    if (0.0f < length.x && 0.0f < length.y && 0.0f < length.z) return dir * (V4::splat(radius) / length);

    return {radius, 0, 0, 0};
}

}  // namespace LyN::MotionLibrary
