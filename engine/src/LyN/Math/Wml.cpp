#include "Math/Wml.h"

#include <cmath>

// Wild Magic 2's moving sphere intersections as ZOMBI.exe has them (0xBBA750 and the functions it
// calls). Transcribed from the exe, operation by operation; built with -ffp-contract=off, so every
// expression keeps its shape.
//  - The sphere against a triangle (findIntersection, 0xBBA750): the plane test, then the edge or vertex that
//    the sphere meets (findSphereVertexIntersection 0xBBC2B0, findTriSphereCoplanar 0xBBC5F0).
//  - The sphere against a segment (findIntersection with a segment, 0xBCDFD0; findDeepestIntersection 0xBCDB20;
//    findSegmentCapsule 0xBE3EC0 over findLineCapsule 0xBE3430).
//  - Wml::Vector3's operations (dot, squaredLength, normalize, cross) as the exe computes them.
// Was: wml.h / wml.cpp.
// Specified in docs/formats/physics.md, 2.4.

namespace LyN::Math::Wml {

using Gear::Vec3;

namespace {

constexpr f32 kEpsilon = 1e-7f;  // Math<float>::EPSILON, 0x33D6BF95, set by the static initialiser 0xC5C100

// The Wml normal E1 × E0 of an up-facing triangle has z below -0.9 (see kEdge in Wml.h): a hit on one of its edges
// gets the edge code only when the normalised normal's z is under this
constexpr f32 kUpFacingNormalLimit = -0.9f;

constexpr int kTimeCount = 2;            // a line meets a capsule at most twice
constexpr int kTriangleVertexCount = 3;  // vertices (and edges) of a triangle

Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }  // 0xBBA0E0
Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }  // 0xBBA150
Vec3 mul(f32 s, Vec3 v) { return {v.x * s, v.y * s, v.z * s}; }         // 0xBBA000
f32 invSqrt(f32 x) { return 1.0f / std::sqrt(x); }                      // 0xBCDAF0

// Orthonormal basis around a unit W (0xBCD770, Vector3::GenerateOrthonormalBasis with bUnitLengthW).
void orthonormalBasis(Vec3& uAxis, Vec3& vAxis, Vec3 wAxis) {
    if (std::fabs(wAxis.x) < std::fabs(wAxis.y)) {
        const f32 inverseLength = invSqrt(wAxis.y * wAxis.y + wAxis.z * wAxis.z);
        uAxis = {0, wAxis.z * inverseLength, -wAxis.y * inverseLength};
    } else {
        const f32 inverseLength = invSqrt(wAxis.x * wAxis.x + wAxis.z * wAxis.z);
        uAxis = {-wAxis.z * inverseLength, 0, wAxis.x * inverseLength};
    }

    vAxis = {wAxis.y * uAxis.z - wAxis.z * uAxis.y, wAxis.z * uAxis.x - wAxis.x * uAxis.z,
             wAxis.x * uAxis.y - wAxis.y * uAxis.x};
}

struct Capsule {  // Wml::Capsule3<float> (0xBE3320): origin, direction, radius
    Vec3 origin;
    Vec3 direction;
    f32 radius = 0;
};

// The line origin + t·direction against a capsule (0xBE3430, WmlIntrLin3Cap3's Find): up to two
// times, cylinder wall first, then the two end hemispheres.
// One exe routine (a quadratic solved against the wall and each hemisphere), kept whole.
int findLineCapsule(Vec3 origin, Vec3 direction, const Capsule& capsule, f32 times[kTimeCount]) {
    Vec3 wAxis = capsule.direction;
    const f32 axisLength = Wml::normalize(wAxis);
    Vec3 uAxis;
    Vec3 vAxis;

    orthonormalBasis(uAxis, vAxis, wAxis);

    // The line in the capsule's frame (u, v, w): its direction (made a unit vector) and its origin
    Vec3 localDirection{Wml::dot(uAxis, direction), Wml::dot(vAxis, direction), Wml::dot(wAxis, direction)};
    const f32 directionLength = Wml::normalize(localDirection);
    const f32 inverseDirectionLength = 1.0f / directionLength;
    const Vec3 originOffset = sub(origin, capsule.origin);
    const Vec3 localOrigin{Wml::dot(uAxis, originOffset), Wml::dot(vAxis, originOffset), Wml::dot(wAxis, originOffset)};
    f32 radiusSq = capsule.radius * capsule.radius;

    if (1.0f - kEpsilon <= std::fabs(localDirection.z) || directionLength < kEpsilon) {
        // Parallel to the axis
        const f32 along = Wml::dot(capsule.direction, direction);
        const f32 discriminant = (radiusSq - localOrigin.x * localOrigin.x) - localOrigin.y * localOrigin.y;
        if (along < 0 && discriminant >= 0) {
            times[0] = (localOrigin.z + std::sqrt(discriminant)) * inverseDirectionLength;
            times[1] = -((axisLength - localOrigin.z) + std::sqrt(discriminant)) * inverseDirectionLength;
            return 2;
        }

        if (along > 0 && discriminant >= 0) {
            times[0] = -(localOrigin.z + std::sqrt(discriminant)) * inverseDirectionLength;
            times[1] = ((axisLength - localOrigin.z) + std::sqrt(discriminant)) * inverseDirectionLength;
            return 2;
        }

        return 0;
    }

    // The cylinder wall: the quadratic a·s² + 2·b·s + c = 0 on the line's (x, y) against the radius
    const f32 quadraticA = localDirection.x * localDirection.x + localDirection.y * localDirection.y;
    f32 quadraticB = localOrigin.x * localDirection.x + localOrigin.y * localDirection.y;
    f32 quadraticC = (localOrigin.x * localOrigin.x + localOrigin.y * localOrigin.y) - radiusSq;
    f32 discriminant = quadraticB * quadraticB - quadraticA * quadraticC;

    if (discriminant < 0) return 0;

    int hitCount = 0;
    if (discriminant <= 0) {
        const f32 axisPosition = (-quadraticB / quadraticA) * localDirection.z + localOrigin.z;
        if (0 <= axisPosition && axisPosition <= axisLength) {
            times[0] = (-quadraticB / quadraticA) * inverseDirectionLength;
            return 1;
        }
    } else {
        const f32 root = std::sqrt(discriminant);
        f32 solution = (-quadraticB - root) * (1.0f / quadraticA);
        f32 axisPosition = solution * localDirection.z + localOrigin.z;

        if (0 <= axisPosition && axisPosition <= axisLength) {
            times[0] = solution * inverseDirectionLength;
            hitCount = 1;
        }

        solution = (-quadraticB + std::sqrt(discriminant)) * (1.0f / quadraticA);
        axisPosition = solution * localDirection.z + localOrigin.z;
        if (0 <= axisPosition && axisPosition <= axisLength) {
            times[hitCount] = solution * inverseDirectionLength;
            hitCount++;
        }

        if (hitCount == 2) return 2;
    }

    // Bottom hemisphere
    quadraticB = localOrigin.z * localDirection.z + quadraticB;
    quadraticC = localOrigin.z * localOrigin.z + quadraticC;
    discriminant = quadraticB * quadraticB - quadraticC;
    if (discriminant <= 0) {
        if (discriminant == 0 && -quadraticB * localDirection.z + localOrigin.z <= 0) {
            times[hitCount] = -quadraticB * inverseDirectionLength;
            if (++hitCount == 2) return 2;
        }
    } else {
        f32 solution = -quadraticB - std::sqrt(discriminant);
        if (solution * localDirection.z + localOrigin.z <= 0) {
            times[hitCount] = solution * inverseDirectionLength;
            if (++hitCount == 2) return 2;
        }

        solution = -quadraticB + std::sqrt(discriminant);
        if (solution * localDirection.z + localOrigin.z <= 0) {
            times[hitCount] = solution * inverseDirectionLength;
            if (++hitCount == 2) return 2;
        }
    }

    // Top hemisphere
    quadraticB = quadraticB - localDirection.z * axisLength;
    discriminant = quadraticB * quadraticB - ((axisLength - localOrigin.z * 2.0f) * axisLength + quadraticC);
    if (discriminant <= 0) {
        if (discriminant == 0 && axisLength <= -quadraticB * localDirection.z + localOrigin.z) {
            times[hitCount] = -quadraticB * inverseDirectionLength;
            hitCount++;
        }
    } else {
        f32 solution = -quadraticB - std::sqrt(discriminant);
        if (axisLength <= solution * localDirection.z + localOrigin.z) {
            times[hitCount] = solution * inverseDirectionLength;
            if (++hitCount == 2) return 2;
        }

        solution = -quadraticB + std::sqrt(discriminant);
        if (axisLength <= solution * localDirection.z + localOrigin.z) {
            times[hitCount] = solution * inverseDirectionLength;
            hitCount++;
        }
    }

    return hitCount;
}

// Segment against capsule (0xBE3EC0, WmlIntrSeg3Cap3's FindIntersection with the times returned):
// the quantity counts the times in [0, 1], but the times are left as Find returned them, unclipped.
bool findSegmentCapsule(const Segment& segment, const Capsule& capsule, int& quantity, Vec3 points[kTimeCount],
                        f32 times[kTimeCount]) {
    quantity = findLineCapsule(segment.origin, segment.direction, capsule, times);
    int kept = 0;
    for (int i = 0; i < quantity; i++) {
        if (0 <= times[i] && times[i] <= 1.0f) {
            points[kept++] = add(segment.origin, mul(times[i], segment.direction));
        }
    }

    quantity = kept;
    return quantity > 0;
}

// The point of the segment closest to the sphere's centre (0xBCE8D0).
void closestPoint(const Segment& segment, const Sphere& sphere, Vec3& point) {
    const f32 squaredDirection = Wml::squaredLength(segment.direction);
    const Vec3 toCenter = sub(sphere.center, segment.origin);
    f32 t = Wml::dot(toCenter, segment.direction) / squaredDirection;

    if (t <= 1.0f) {
        if (t < 0) t = 0;
    } else {
        t = 1;
    }

    point = add(segment.origin, mul(t, segment.direction));
}

// Wml's FindTriSphrCoplanarIntersection (0xBBC5F0): the sphere crosses the triangle's plane with its
// centre outside, next to vertex `vertex`; picks the edge before or after it and tests that edge.
bool findTriSphereCoplanar(int vertex, const Vec3 vertices[kTriangleVertexCount], Vec3 normal, Vec3 sideNormal,
                           Vec3 side, const Sphere& sphere, Vec3 triVelocity, Vec3 sphVelocity, f32& tFirst, f32 tMax,
                           int& quantity, Vec3 points[kMaxContactPoints]) {
    const Vec3 diff = sub(vertices[vertex], sphere.center);
    if (Wml::squaredLength(diff) < sphere.radius * sphere.radius) {  // the vertex is inside the sphere: no contact
        tFirst = 0;
        return false;
    }

    const Vec3 relativeVelocity = sub(sphVelocity, triVelocity);
    if (!(0 < Wml::dot(relativeVelocity, diff))) return false;  // moving away

    const f32 start = Wml::dot(sideNormal, vertices[vertex]);
    const f32 origin = Wml::dot(sideNormal, sphere.center);
    f32 speed = Wml::dot(sideNormal, relativeVelocity);

    if (speed == 0) speed = kEpsilon;

    const f32 time = (start - origin) / speed;
    const Vec3 contactPoint = add(sphere.center, mul(time, relativeVelocity));
    const f32 vertexSide = Wml::dot(side, vertices[vertex]);
    const f32 pointSide = Wml::dot(side, contactPoint);
    Segment segment;

    if (pointSide < vertexSide) {
        segment.origin = vertex == 0 ? vertices[2] : vertices[vertex - 1];
        segment.direction = sub(vertices[vertex], segment.origin);
    } else {
        segment.origin = vertices[vertex];
        segment.direction = sub(vertices[(vertex + 1) % kTriangleVertexCount], vertices[vertex]);
    }

    return findIntersection(segment, triVelocity, sphere, sphVelocity, tFirst, tMax, quantity, points, normal);
}

}  // namespace

f32 dot(Vec3 a, Vec3 b) {
    f32 sum = 0;
    sum = a.x * b.x + sum;
    sum = a.y * b.y + sum;
    sum = a.z * b.z + sum;

    return sum;
}

f32 squaredLength(Vec3 a) { return Wml::dot(a, a); }

f32 normalize(Vec3& a) {
    const f32 length = std::sqrt(Wml::squaredLength(a));  // 0xBBCBD0
    if (length <= kEpsilon) {
        a = {0, 0, 0};
        return 0;
    }

    const f32 inverseLength = 1.0f / length;
    a = {a.x * inverseLength, a.y * inverseLength, a.z * inverseLength};
    return length;
}

Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

bool findSphereVertexIntersection(Vec3 vertex, const Sphere& sphere, Vec3 sphVelocity, Vec3 triVelocity, f32& tFirst,
                                  f32 tMax, int& quantity, Vec3 points[kMaxContactPoints]) {
    const Vec3 relativeVelocity = sub(sphVelocity, triVelocity);
    const Vec3 offset = sub(sphere.center, vertex);
    const Vec3 offsetCrossVelocity = Wml::cross(offset, relativeVelocity);
    const f32 radiusSq = sphere.radius * sphere.radius;
    const f32 velocitySq = Wml::squaredLength(relativeVelocity);

    if (!(Wml::squaredLength(offsetCrossVelocity) <= radiusSq * velocitySq)) {
        return false;  // the path passes beside the vertex
    }

    const f32 offsetDotVelocity = Wml::dot(offset, relativeVelocity);
    const f32 gap = Wml::squaredLength(offset) - radiusSq;
    const f32 inverseRoot = invSqrt(std::fabs(offsetDotVelocity * offsetDotVelocity - velocitySq * gap));

    // No check of the direction: a sphere moving away gets a negative time (the exe's behaviour).
    tFirst = (gap * inverseRoot) / (1.0f - offsetDotVelocity * inverseRoot);
    if (!(tFirst <= tMax)) return false;

    quantity = 1;
    points[0] = add(vertex, mul(tFirst, triVelocity));

    return true;
}

bool findDeepestIntersection(const Segment& segment, const Sphere& sphere, Vec3& point) {
    const Vec3 offset = sub(segment.origin, sphere.center);
    const f32 quadraticA = Wml::squaredLength(segment.direction);
    const f32 quadraticB = Wml::dot(offset, segment.direction);
    const f32 quadraticC = Wml::squaredLength(offset) - sphere.radius * sphere.radius;
    const f32 discriminant = quadraticB * quadraticB - quadraticA * quadraticC;

    if (!(0 <= discriminant)) return false;

    if (discriminant <= 0) {
        const f32 t = -quadraticB / quadraticA;
        if (t < 0 || 1.0f < t) return false;

        point = add(segment.origin, mul(t, segment.direction));
        return true;
    }

    const f32 root = std::sqrt(discriminant);
    const f32 inverseA = 1.0f / quadraticA;
    const f32 t0 = (-quadraticB - root) * inverseA;
    const f32 t1 = (-quadraticB + root) * inverseA;

    if (1.0f < t0 || t1 < 0) return false;

    if (t0 < 0 || !(t1 <= 1.0f)) {
        closestPoint(segment, sphere, point);
        return true;
    }

    const Vec3 point0 = add(segment.origin, mul(t0, segment.direction));
    const Vec3 point1 = add(segment.origin, mul(t1, segment.direction));
    const Vec3 sum = add(point0, point1);
    const f32 half = 1.0f / 2.0f;  // 0xBCD620: v · (1/s)

    point = {half * sum.x, half * sum.y, half * sum.z};
    return true;
}

bool findIntersection(const Segment& segment, Vec3 segVelocity, const Sphere& sphere, Vec3 sphVelocity, f32& tFirst,
                      f32 /*tMax: not tested*/, int& quantity, Vec3 points[kMaxContactPoints], Vec3 triNormal) {
    if (findDeepestIntersection(segment, sphere, points[0])) {  // overlapping the edge already
        tFirst = -1.0f;
        quantity = kEdge;
        return true;
    }

    Capsule capsule;
    capsule.origin = segment.origin;
    capsule.direction = segment.direction;
    capsule.radius = sphere.radius;

    Segment path;
    path.origin = sphere.center;
    path.direction = sub(sphVelocity, segVelocity);

    Vec3 clipped[kTimeCount];
    f32 times[kTimeCount] = {0, 0};
    if (!findSegmentCapsule(path, capsule, quantity, clipped, times)) return false;

    // The earlier of the two times (the first when only one is kept)
    tFirst = quantity == 1 ? times[0] : (times[1] > times[0] ? times[0] : times[1]);

    const Vec3 segOrigin = add(segment.origin, mul(tFirst, segVelocity));
    const Vec3 center = add(sphere.center, mul(tFirst, sphVelocity));
    const f32 originDot = Wml::dot(segment.direction, segOrigin);
    const f32 endDot = Wml::squaredLength(segment.direction) + originDot;
    const f32 sphereDot = Wml::dot(segment.direction, center);

    if (originDot <= sphereDot) {
        if (sphereDot <= endDot) {
            points[0] = add(segOrigin, mul((sphereDot - originDot) / (endDot - originDot), segment.direction));
        } else {
            points[0] = add(segOrigin, segment.direction);
        }
    } else {
        points[0] = segOrigin;
    }

    Vec3 normal = triNormal;
    Wml::normalize(normal);
    quantity = kUpFacingNormalLimit <= normal.z ? 1 : kEdge;  // an edge of an up-facing triangle (E1 × E0 points down)
    return true;
}

bool findIntersection(const Triangle& triangle, Vec3 triVelocity, const Sphere& sphere, Vec3 sphVelocity, f32& tFirst,
                      f32 tMax, int& quantity, Vec3 points[kMaxContactPoints]) {
    const Vec3 vertices[kTriangleVertexCount] = {triangle.origin, add(triangle.origin, triangle.edge0),
                                                 add(triangle.origin, triangle.edge1)};
    const Vec3 edges[kTriangleVertexCount] = {sub(vertices[1], vertices[0]), sub(vertices[2], vertices[1]),
                                              sub(vertices[0], vertices[2])};

    tFirst = 0;

    Vec3 normal = Wml::cross(edges[1], edges[0]);
    const f32 normalDotCenter = Wml::dot(normal, sphere.center);
    const f32 normalRadiusSq = Wml::squaredLength(normal) * sphere.radius * sphere.radius;
    const f32 normalDotVertex = Wml::dot(normal, vertices[0]);
    const f32 planeDistance = normalDotCenter - normalDotVertex;
    const Vec3 edgeCrossNormals[kTriangleVertexCount] = {Wml::cross(edges[0], normal), Wml::cross(edges[1], normal),
                                                         Wml::cross(edges[2], normal)};

    // The sphere against edge i (the normal as it is at the call: normalised once the plane test has done so)
    auto findEdge = [&](int i) {
        Segment segment{vertices[i], edges[i]};
        return findIntersection(segment, triVelocity, sphere, sphVelocity, tFirst, tMax, quantity, points, normal);
    };

    if (normalRadiusSq < planeDistance * planeDistance) {
        // The sphere doesn't touch the triangle's plane
        const Vec3 relativeVelocity = sub(sphVelocity, triVelocity);
        Wml::normalize(normal);

        Vec3 spherePoint;
        if (normalDotCenter > normalDotVertex) {
            if (!(Wml::dot(relativeVelocity, normal) < 0)) return false;  // moving away

            spherePoint = sub(sphere.center, mul(sphere.radius, normal));
        } else {
            if (!(0 < Wml::dot(relativeVelocity, normal))) return false;

            spherePoint = add(sphere.center, mul(sphere.radius, normal));
        }

        const f32 time =
            (Wml::dot(normal, vertices[0]) - Wml::dot(normal, spherePoint)) / Wml::dot(normal, relativeVelocity);
        const Vec3 at = add(spherePoint, mul(time, relativeVelocity));
        bool inside[kTriangleVertexCount];

        for (int i = 0; i < kTriangleVertexCount; i++) {
            inside[i] = Wml::dot(edgeCrossNormals[i], vertices[i]) <= Wml::dot(edgeCrossNormals[i], at);
        }

        if (!inside[0]) {
            if (!inside[1]) {
                if (!inside[2]) return false;

                return findSphereVertexIntersection(vertices[1], sphere, sphVelocity, triVelocity, tFirst, tMax,
                                                    quantity, points);
            }

            if (!inside[2]) {
                return findSphereVertexIntersection(vertices[0], sphere, sphVelocity, triVelocity, tFirst, tMax,
                                                    quantity, points);
            }

            return findEdge(0);
        }

        if (!inside[1]) {
            if (!inside[2]) {
                return findSphereVertexIntersection(vertices[2], sphere, sphVelocity, triVelocity, tFirst, tMax,
                                                    quantity, points);
            }

            return findEdge(1);
        }

        if (!inside[2]) return findEdge(2);
        if (!(time <= tMax)) return false;

        tFirst = time;
        quantity = 1;
        points[0] = add(at, mul(time, triVelocity));

        return true;
    }

    // The sphere touches the plane now
    bool inside[kTriangleVertexCount];
    for (int i = 0; i < kTriangleVertexCount; i++) {
        inside[i] = 0 <= Wml::dot(edgeCrossNormals[i], sphere.center) - Wml::dot(edgeCrossNormals[i], vertices[i]);
    }

    if (!inside[0]) {
        if (!inside[1]) {
            if (!inside[2]) return false;

            return findTriSphereCoplanar(1, vertices, normal, edgeCrossNormals[1], edges[1], sphere, triVelocity,
                                         sphVelocity, tFirst, tMax, quantity, points);
        }

        if (!inside[2]) {
            return findTriSphereCoplanar(0, vertices, normal, edgeCrossNormals[0], edges[0], sphere, triVelocity,
                                         sphVelocity, tFirst, tMax, quantity, points);
        }

        return findEdge(0);
    }

    if (!inside[1]) {
        if (!inside[2]) {
            return findTriSphereCoplanar(2, vertices, normal, edgeCrossNormals[2], edges[2], sphere, triVelocity,
                                         sphVelocity, tFirst, tMax, quantity, points);
        }

        return findEdge(1);
    }

    if (!inside[2]) return findEdge(2);

    // The centre is over the face: LyN's code 666 (Wml returns no intersection here). The point is
    // the centre projected onto the plane.
    Vec3 unit = normal;
    Wml::normalize(unit);

    const Vec3 top = add(sphere.center, mul(sphere.radius, unit));
    const f32 unitDotVertex = Wml::dot(unit, vertices[0]);
    const f32 unitDotTop = Wml::dot(unit, top);

    tFirst = -1.0f;
    quantity = kEmbedded;
    points[0] = add(top, mul(unitDotVertex - unitDotTop, unit));
    return true;
}

}  // namespace LyN::Math::Wml
