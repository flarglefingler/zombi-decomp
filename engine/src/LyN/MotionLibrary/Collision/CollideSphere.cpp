#include "MotionLibrary/Collision/CollideSphere.h"

#include <cmath>
#include <bit>

#include "MotionLibrary/Shapes/shape_sphere.h"
#include "MotionLibrary/Shapes/shape_box.h"
#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Collision/Gjk.h"
#include "MotionLibrary/Shapes/ShapeConvex.h"

// CollideSphere (source): the four sphere routines of the narrowphase's pair table (sphere with sphere, box,
// capsule and convex hull), each writing the one contact of the pair, from the sphere to the other shape.
// Was: collide_sphere_sphere.cpp, collide_sphere_box.cpp, collide_sphere_capsule.cpp, collide_sphere_hull.cpp.
// Specified in docs/formats/motion_library.md 8.4.

namespace LyN::MotionLibrary {

namespace {

constexpr u32 kConvexKey = 0xFFFF0000u;  // the key of a convex pair's contact (+0x2C): no triangle, no patch

// The squared distance from the centre to the box's nearest point above which the centre counts as outside the box
// (1e−2 from it)
constexpr f32 kCentreOutsideDistanceSquared = 1e-4f;

// The GJK walk's iteration limit for the sphere centre against the hull (0x926BC0's call of 0x89ED50)
constexpr i32 kHullPointMaxIterations = 0x10;

// The distance above which the sphere and the hull's closest points are apart (0xCB37A0: FLT_EPSILON)
constexpr f32 kFloatEpsilon = std::bit_cast<f32>(0x34000000u);

// The start of the least-depth search over the hull's faces (0xCB2290: FLT_MAX)
constexpr f32 kFloatMax = std::bit_cast<f32>(0x7F7FFFFFu);

}  // namespace

u32 collideSphereSphere(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& sphereA = static_cast<const ShapeSphere&>(*pair.shapeA);
    const auto& sphereB = static_cast<const ShapeSphere&>(*pair.shapeB);
    const Frame frameA = masked(pair.frameA), frameB = masked(pair.frameB);  // 0x925E20
    const f32 radiiSum = sphereB.radius + sphereA.radius;
    const V4 centreA = frameA.t, centreB = frameB.t;
    const V4 centreOffset = centreB - centreA;
    const V4 distanceSquared = dot4(centreOffset, centreOffset);

    // The test is on the squared distance against the squared sum, so overlapping or touching
    if (!(distanceSquared.x <= radiiSum * radiiSum)) return 0;

    const V4 length = sqrt4(distanceSquared);
    const f32 threshold = radiiSum * 0.5f * 1e-05f;
    V4 normal{0, 0, 1, 0};  // 0xD25170 when the centres coincide
    V4 pointOnA = centreA, pointOnB = centreB;

    if (threshold < length.x) {
        normal = centreOffset / length;
        pointOnA = centreA + normal * V4::splat(sphereA.radius);
        pointOnB = centreB - normal * V4::splat(sphereB.radius);
    }

    Contact& contact = out[0];
    contact.normal = normal.xyz();

    // MINPS(length − sum, 0): +0 for a separation that is not below zero
    contact.separation = min4(length - V4::splat(radiiSum), V4{}).x;
    contact.pointA = pointOnA.xyz();
    contact.featureId = 0;
    contact.pointB = pointOnB.xyz();
    contact.key = kConvexKey;

    return 1;
}

namespace {

// 0x925F60: the box's point nearest c, (((T + c0·r0) + c1·r1) + c2·r2), each ci its axis's
// projection of c − T ((y + x) + z) clamped by MINPS(·, h) then MAXPS(·, −h)
V4 closestOnBox(const Frame& frame, V4 halfExtents, V4 centre) {
    const V4 offset = centre - frame.t;
    auto clamp = [](f32 value, f32 halfExtent) {
        const f32 minimum = value < halfExtent ? value : halfExtent;  // MINPS

        return minimum > -halfExtent ? minimum : -halfExtent;  // MAXPS
    };

    V4 nearest = frame.t;
    nearest = nearest + V4::splat(clamp(dot3(offset, frame.r0), halfExtents.x)) * frame.r0;
    nearest = nearest + V4::splat(clamp(dot3(offset, frame.r1), halfExtents.y)) * frame.r1;
    nearest = nearest + V4::splat(clamp(dot3(offset, frame.r2), halfExtents.z)) * frame.r2;

    return nearest;
}

}  // namespace

u32 collideSphereBox(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& sphere = static_cast<const ShapeSphere&>(*pair.shapeA);
    const auto& box = static_cast<const ShapeBox&>(*pair.shapeB);
    const Frame sphereFrame = masked(pair.frameA), boxFrame = masked(pair.frameB);
    const V4 halfExtents = V4::from(box.halfExtents);
    const V4 centre = sphereFrame.t;
    const V4 nearest = closestOnBox(boxFrame, halfExtents, centre);
    const V4 toNearest = nearest - centre;
    const V4 distanceSquared = dot4(toNearest, toNearest);
    const V4 radius = V4::splat(sphere.radius);

    if (!(distanceSquared.x <= radius.x * radius.x)) return 0;

    Contact& contact = out[0];
    if (kCentreOutsideDistanceSquared < distanceSquared.x) {
        // 0x926166: the centre outside the box
        const V4 length = sqrt4(distanceSquared);
        const V4 normal = toNearest / length;
        const V4 separation = length - radius;

        contact.normal = normal.xyz();
        contact.separation = separation.x;
        contact.pointA = (nearest - normal * separation).xyz();
        contact.pointB = nearest.xyz();
    } else {
        // 0x9261CF: inside: the face of least depth (the first of equals: x before y, x and y
        // before z)
        const V4 local = rowDots(boxFrame.rotation(), centre - boxFrame.t);
        const f32 depthX = halfExtents.x - std::abs(local.x);
        const f32 depthY = halfExtents.y - std::abs(local.y);
        const f32 depthZ = halfExtents.z - std::abs(local.z);
        u32 axis;

        if (depthX < depthY)
            axis = depthX < depthZ ? 0 : 2;
        else
            axis = depthY < depthZ ? 1 : 2;

        static const V4 kFaceAxes[3] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}};  // 0xD25130, 0xD25160, 0xD25170

        // Nested ternaries kept: an if chain compiles to other instructions
        const f32 depth = axis == 0 ? depthX : (axis == 1 ? depthY : depthZ);
        const f32 localOnAxis = axis == 0 ? local.x : (axis == 1 ? local.y : local.z);

        const V4 localAxis = localOnAxis < 0.0f ? -kFaceAxes[axis] : kFaceAxes[axis];
        const V4 worldAxis = mulRows(boxFrame.rotation(), localAxis);

        contact.normal = (-worldAxis).xyz();
        contact.separation = -(radius.x + depth);
        contact.pointA = (centre - radius * worldAxis).xyz();
        contact.pointB = (V4::splat(depth) * worldAxis + centre).xyz();
    }

    contact.featureId = 0;
    contact.key = kConvexKey;

    return 1;
}

u32 collideSphereCapsule(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& sphere = static_cast<const ShapeSphere&>(*pair.shapeA);
    const auto& capsule = static_cast<const ShapeCapsule&>(*pair.shapeB);
    const Frame sphereFrame = masked(pair.frameA), capsuleFrame = masked(pair.frameB);  // 0x926A40
    const V4 zero{};
    const V4 one = V4::splat(1.0f);  // 0xD25210
    const f32 sphereRadius = sphere.radius, capsuleRadius = capsule.radius;
    const f32 halfLength = capsule.halfLength;
    const f32 low = -halfLength, span = halfLength + halfLength;

    // The segment: p0 = (0, −h, 0) and d = (0, 2h, 0) through the frame, each as the exe adds the
    // zero products of the other two rows
    const V4 segmentStart =
        ((capsuleFrame.r2 * zero + capsuleFrame.r0 * zero) + capsuleFrame.t) + V4::splat(low) * capsuleFrame.r1;
    const V4 segmentDirection = (capsuleFrame.r2 * zero + V4::splat(span) * capsuleFrame.r1) + capsuleFrame.r0 * zero;
    const V4 centre = sphereFrame.t;
    const V4 along = (centre - segmentStart) * segmentDirection;
    const V4 numerator = along.sumYXZ();
    const V4 denominator = (segmentDirection * segmentDirection).sumYXZ();
    V4 t = numerator / denominator;

    t = max4(min4(t, one), zero);

    const V4 nearest = t * segmentDirection + segmentStart;
    const V4 toAxis = nearest - centre;
    const V4 distanceSquared = dot4(toAxis, toAxis);
    const f32 radiiSum = sphereRadius + capsuleRadius;

    if (!(distanceSquared.x < radiiSum * radiiSum)) return 0;

    const f32 threshold = radiiSum * 1e-05f * 0.5f;
    V4 normal;
    f32 separation = 0.0f;

    if (std::fabs(distanceSquared.x - 0.0f) <= threshold) {
        // The centre on the axis: a vector perpendicular to it (0x90A130), no separation
        const V4 perpendicularToAxis = perpendicular(segmentDirection);
        normal = (one / sqrt4(dot4(perpendicularToAxis, perpendicularToAxis))) * perpendicularToAxis;
    } else {
        separation = (sqrt4(distanceSquared) - V4::splat(radiiSum)).x;
        normal = (one / sqrt4(dot4(toAxis, toAxis))) * toAxis;
    }

    Contact& contact = out[0];
    contact.normal = normal.xyz();
    contact.separation = separation;
    contact.pointA = (normal * V4::splat(sphereRadius) + centre).xyz();
    contact.featureId = 0;
    contact.pointB = (nearest - normal * V4::splat(capsuleRadius)).xyz();
    contact.key = kConvexKey;

    return 1;
}

u32 collideSphereHull(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& sphere = static_cast<const ShapeSphere&>(*pair.shapeA);
    const auto& hull = static_cast<const ShapeConvex&>(*pair.shapeB);
    const Frame sphereFrame = masked(pair.frameA), hullFrame = masked(pair.frameB);  // 0x926F30
    const V4 one = V4::splat(1.0f);                                                  // 0xD25210
    const V4 radius = V4::splat(sphere.radius);
    const V4 centre = sphereFrame.t;

    // 0x926BC0: the GJK distance from the hull to the centre; none beyond the radius
    const GjkResult gjk = gjkHullPoint(hullFrame, hull, centre, kHullPointMaxIterations);
    if (radius.x < gjk.distance.x) return 0;

    Contact& contact = out[0];
    contact.featureId = 0;
    contact.key = kConvexKey;

    if (kFloatEpsilon < gjk.distance.x) {  // 0xCB37A0: FLT_EPSILON
        // 0x926CCA: apart: the normal from the centre to the hull's point
        const V4 offset = gjk.onA - gjk.onB;
        const V4 normal = (one / sqrt4(dot4(offset, offset))) * offset;

        contact.normal = normal.xyz();
        contact.separation = (gjk.distance - radius).x;
        contact.pointA = (normal * radius + centre).xyz();
        contact.pointB = gjk.onA.xyz();

        return 1;
    }

    // 0x926D6A: the centre inside: the hull's face it's least deep behind (its plane in the world,
    // the depth −(c·n − d); the first of equals), the normal into that face
    const Polytope& polytope = hull.polytope();
    f32 leastDepth = kFloatMax;  // 0xCB2290: FLT_MAX
    V4 leastDepthNormal{};

    for (u32 i = 0; i < polytope.faceCount; i++) {
        const PolytopeFace& face = polytope.faces[i];
        const V4 normal = mulRows(hullFrame.rotation(), V4::from(face.normal));
        const f32 planeOffset = dot3(normal, hullFrame.t) + face.offset;
        const f32 depth = -(dot3(centre, normal) - planeOffset);

        if (depth < leastDepth) {
            leastDepth = depth;
            leastDepthNormal = normal;
        }
    }

    contact.normal = (-leastDepthNormal).xyz();
    contact.separation = -(leastDepth + radius.x);
    contact.pointA = ((-radius) * leastDepthNormal + centre).xyz();
    contact.pointB = (leastDepthNormal * V4::splat(leastDepth) + centre).xyz();

    return 1;
}

}  // namespace LyN::MotionLibrary
