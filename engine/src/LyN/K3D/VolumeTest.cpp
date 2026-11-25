#include "K3D/VolumeTest.h"

#include <cmath>

namespace LyN::K3D {

namespace {

// 0x49CF00: a plane's distance to a point, summed (n.y p.y + n.x p.x) + n.z p.z + d
f32 planeDistance(const std::array<f32, 4>& plane, Gear::Vec3 point) {
    return ((plane[1] * point.y + plane[0] * point.x) + plane[2] * point.z) + plane[3];
}

// The cone's test of one plane (0xB795C0, 0xB79690): the length of axis x normal (0x498B10, 0x478EA0), and the
// distance of the apex and of the two discs' centres
struct ConeAgainstPlane {
    f32 apex, shoulder, end, spread;
};

ConeAgainstPlane coneAgainstPlane(const Gear::Mat4& world, const ConeShape& cone, const std::array<f32, 4>& plane) {
    const f32* m = world.m;
    const Gear::Vec3 position{m[12], m[13], m[14]};
    const Gear::Vec3 axis{m[4], m[5], m[6]};  // the matrix's second row (the cone points along the object's +Y)

    // 0x47EBF0: the disc centres, position + axis x distance
    const Gear::Vec3 shoulderCenter{position.x + axis.x * cone.shoulderDistance,
                                    position.y + axis.y * cone.shoulderDistance,
                                    position.z + axis.z * cone.shoulderDistance};
    const Gear::Vec3 endCenter{position.x + axis.x * cone.length, position.y + axis.y * cone.length,
                               position.z + axis.z * cone.length};

    // 0x498B10 (axis, plane normal), 0x478EA0: the squared length of the cross product, summed (x x + y y) + z z
    const f32 crossX = axis.y * plane[2] - plane[1] * axis.z;
    const f32 crossY = plane[0] * axis.z - axis.x * plane[2];
    const f32 crossZ = plane[1] * axis.x - axis.y * plane[0];
    const f32 squared = (crossX * crossX + crossY * crossY) + crossZ * crossZ;

    return {planeDistance(plane, position), planeDistance(plane, shoulderCenter), planeDistance(plane, endCenter),
            std::sqrt(squared)};
}

// 0xB79080: the cone's nearest distance to a plane: the apex's, or the discs' (centre less radius x spread)
f32 coneLowest(const ConeAgainstPlane& at, const ConeShape& cone) {
    const f32 shoulder = at.shoulder - at.spread * cone.shoulderRadius;
    const f32 end = at.end - at.spread * cone.endRadius;
    const f32 discs = end - shoulder >= 0.0f ? shoulder : end;
    return discs - at.apex >= 0.0f ? at.apex : discs;
}

}  // namespace

ConeShape ConeShape::make(f32 length, f32 angle) {
    ConeShape shape;
    shape.length = length;
    shape.shoulderDistance = std::cos(angle) * length;
    shape.shoulderRadius = std::sin(angle) * length;
    shape.endRadius =
        angle <= 1e-07f ? 0.0f : shape.shoulderRadius - (length - shape.shoulderDistance) / std::tan(angle);
    return shape;
}

CullVolume CullVolume::box(const Gear::Mat4& world, Gear::Vec3 center, Gear::Vec3 half) {
    CullVolume volume;
    volume.kind = Kind::Box;
    volume.world = world;
    volume.center = center;
    volume.half = half;
    return volume;
}

CullVolume CullVolume::sphere(const Gear::Mat4& world, Gear::Vec3 center, f32 radius) {
    CullVolume volume;
    volume.kind = Kind::Sphere;
    volume.world = world;
    volume.center = center;
    volume.radius = radius;
    return volume;
}

CullVolume CullVolume::spot(const Gear::Mat4& world, const ConeShape& cone) {
    CullVolume volume;
    volume.kind = Kind::Cone;
    volume.world = world;
    volume.cone = cone;
    return volume;
}

bool boxInsidePlanes(const PlaneList& planes, const Gear::Mat4& world, Gear::Vec3 center, Gear::Vec3 half,
                     const std::array<f32, 4>& nearPlane, f32 farDistance) {
    // The box in the world: its centre ((r0.x c.x + r3.x) + r1.x c.y) + r2.x c.z and its three half-axes, the
    // matrix's rows times the half-sizes
    const f32* m = world.m;
    const Gear::Vec3 worldCenter{((m[0] * center.x + m[12]) + m[4] * center.y) + m[8] * center.z,
                                 ((m[1] * center.x + m[13]) + m[5] * center.y) + m[9] * center.z,
                                 ((m[2] * center.x + m[14]) + m[6] * center.y) + m[10] * center.z};
    const Gear::Vec3 axis0{m[0] * half.x, m[1] * half.x, m[2] * half.x};
    const Gear::Vec3 axis1{m[4] * half.y, m[5] * half.y, m[6] * half.y};
    const Gear::Vec3 axis2{m[8] * half.z, m[9] * half.z, m[10] * half.z};

    // One plane as the vector (the centre's distance, n.A0, n.A1, n.A2): the products summed (x y) z, then w
    auto against = [&](const std::array<f32, 4>& plane, f32& distance, f32& reach0, f32& reach1, f32& reach2) {
        distance = ((worldCenter.x * plane[0] + worldCenter.y * plane[1]) + worldCenter.z * plane[2]) + plane[3];
        reach0 = ((axis0.x * plane[0] + axis0.y * plane[1]) + axis0.z * plane[2]) + 0.0f * plane[3];
        reach1 = ((axis1.x * plane[0] + axis1.y * plane[1]) + axis1.z * plane[2]) + 0.0f * plane[3];
        reach2 = ((axis2.x * plane[0] + axis2.y * plane[1]) + axis2.z * plane[2]) + 0.0f * plane[3];
    };

    for (const auto& plane : planes) {
        f32 distance, reach0, reach1, reach2;
        against(plane, distance, reach0, reach1, reach2);

        // refused when the centre is beyond the plane by more than the box's reach
        if ((std::fabs(reach0) + std::fabs(reach1)) < (distance - std::fabs(reach2))) return false;
    }

    // the far distance along the near plane: the box lies wholly behind it shifted by the far distance
    f32 distance, reach0, reach1, reach2;
    against(nearPlane, distance, reach0, reach1, reach2);
    return !(distance + farDistance < -((std::fabs(reach0) + std::fabs(reach1)) + std::fabs(reach2)));
}

Gear::Vec3 sphereWorldCenter(const Gear::Mat4& world, Gear::Vec3 center) {
    const f32* m = world.m;
    return {m[8] * center.z + m[4] * center.y + m[0] * center.x + m[12],
            m[9] * center.z + m[5] * center.y + m[1] * center.x + m[13],
            m[10] * center.z + m[6] * center.y + m[2] * center.x + m[14]};
}

bool sphereInsidePlanes(const PlaneList& planes, Gear::Vec3 worldCenter, f32 radius,
                        const std::array<f32, 4>& nearPlane, f32 farDistance) {
    for (const auto& plane : planes) {
        const f32 distance = plane[0] * worldCenter.x + plane[1] * worldCenter.y + plane[2] * worldCenter.z + plane[3];
        if (distance > 0 && distance - radius > 0) return false;
    }

    const f32 farSide = nearPlane[0] * worldCenter.x + nearPlane[1] * worldCenter.y + nearPlane[2] * worldCenter.z +
                        nearPlane[3] + farDistance;
    return farSide >= 0 || farSide + radius >= 0;
}

bool coneInsidePlanes(const PlaneList& planes, const Gear::Mat4& world, const ConeShape& cone,
                      const std::array<f32, 4>& nearPlane, f32 farDistance) {
    for (const auto& plane : planes) {
        if (coneLowest(coneAgainstPlane(world, cone, plane), cone) > 0.0f) return false;
    }

    return coneLowest(coneAgainstPlane(world, cone, nearPlane), cone) + farDistance >= 0.0f;
}

bool groupsHideCone(const std::vector<PlaneGroup>& groups, const Gear::Mat4& world, const ConeShape& cone) {
    for (const PlaneGroup& group : groups) {
        bool passed = false;
        for (const auto& plane : group.planes) {
            // 0xB79690: the cone's highest distance (the apex's, or a disc's centre plus radius x spread)
            const ConeAgainstPlane at = coneAgainstPlane(world, cone, plane);
            const f32 shoulder = at.shoulder + at.spread * cone.shoulderRadius;
            const f32 end = at.end + at.spread * cone.endRadius;
            const f32 discs = shoulder - end >= 0.0f ? shoulder : end;
            const f32 highest = at.apex - discs < 0.0f ? discs : at.apex;
            if (highest > 0.0f) {
                passed = true;
                break;
            }
        }

        if (!passed) return true;
    }

    return false;
}

bool volumeAccepted(const CullVolume& volume, const PlaneList& planes, const std::vector<PlaneGroup>& groups,
                    const std::array<f32, 4>& nearPlane, f32 farDistance) {
    switch (volume.kind) {
        case CullVolume::Kind::Box:
            return boxInsidePlanes(planes, volume.world, volume.center, volume.half, nearPlane, farDistance) &&
                   !groupsHideOrientedBox(groups, volume.world, volume.center, volume.half);
        case CullVolume::Kind::Sphere: {
            const Gear::Vec3 center = sphereWorldCenter(volume.world, volume.center);
            return sphereInsidePlanes(planes, center, volume.radius, nearPlane, farDistance) &&
                   !groupsHideSphere(groups, center, volume.radius);
        }
        case CullVolume::Kind::Cone:
            return coneInsidePlanes(planes, volume.world, volume.cone, nearPlane, farDistance) &&
                   !groupsHideCone(groups, volume.world, volume.cone);
        case CullVolume::Kind::None:
            break;
    }

    return true;
}

}  // namespace LyN::K3D
