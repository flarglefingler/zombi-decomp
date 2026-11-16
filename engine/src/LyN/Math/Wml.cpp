// Wild Magic 2's moving sphere intersections as ZOMBI.exe has them (0xBBA750 and the functions it
// calls). Transcribed from the exe, operation by operation; built with -ffp-contract=off.
#include "Math/Wml.h"

#include <cmath>

namespace LyN::Math::Wml {

using Gear::Vec3;

namespace {

constexpr f32 kEpsilon = 1e-7f;  // Math<float>::EPSILON, 0x33D6BF95, set by the static initialiser 0xC5C100

Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }  // 0xBBA0E0
Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }  // 0xBBA150
Vec3 mul(f32 s, Vec3 v) { return {v.x * s, v.y * s, v.z * s}; }         // 0xBBA000
f32 invSqrt(f32 x) { return 1.0f / std::sqrt(x); }                      // 0xBCDAF0

// Orthonormal basis around a unit W (0xBCD770, Vector3::GenerateOrthonormalBasis with bUnitLengthW).
void orthonormalBasis(Vec3& u, Vec3& v, Vec3 w) {
    if (std::fabs(w.x) < std::fabs(w.y)) {
        const f32 inv = invSqrt(w.y * w.y + w.z * w.z);
        u = {0, w.z * inv, -w.y * inv};
    } else {
        const f32 inv = invSqrt(w.x * w.x + w.z * w.z);
        u = {-w.z * inv, 0, w.x * inv};
    }

    v = {w.y * u.z - w.z * u.y, w.z * u.x - w.x * u.z, w.x * u.y - w.y * u.x};
}

struct Capsule {  // Wml::Capsule3<float> (0xBE3320): origin, direction, radius
    Vec3 origin, direction;
    f32 radius = 0;
};

// The line origin + t·direction against a capsule (0xBE3430, WmlIntrLin3Cap3's Find): up to two
// times, cylinder wall first, then the two end hemispheres.
int findLineCapsule(Vec3 origin, Vec3 direction, const Capsule& capsule, f32 t[2]) {
    Vec3 w = capsule.direction;
    const f32 wLength = Wml::normalize(w);
    Vec3 u, v;

    orthonormalBasis(u, v, w);
    Vec3 d{Wml::dot(u, direction), Wml::dot(v, direction), Wml::dot(w, direction)};
    const f32 dLength = Wml::normalize(d);
    const f32 invDLength = 1.0f / dLength;
    const Vec3 diff = sub(origin, capsule.origin);
    const Vec3 p{Wml::dot(u, diff), Wml::dot(v, diff), Wml::dot(w, diff)};
    f32 radiusSq = capsule.radius * capsule.radius;

    if (1.0f - kEpsilon <= std::fabs(d.z) || dLength < kEpsilon) {
        // Parallel to the axis
        const f32 along = Wml::dot(capsule.direction, direction);
        const f32 discr = (radiusSq - p.x * p.x) - p.y * p.y;
        if (along < 0 && discr >= 0) {
            t[0] = (p.z + std::sqrt(discr)) * invDLength;
            t[1] = -((wLength - p.z) + std::sqrt(discr)) * invDLength;
            return 2;
        }

        if (along > 0 && discr >= 0) {
            t[0] = -(p.z + std::sqrt(discr)) * invDLength;
            t[1] = ((wLength - p.z) + std::sqrt(discr)) * invDLength;
            return 2;
        }

        return 0;
    }

    const f32 a = d.x * d.x + d.y * d.y;
    f32 b = p.x * d.x + p.y * d.y;
    f32 c = (p.x * p.x + p.y * p.y) - radiusSq;
    f32 discr = b * b - a * c;

    if (discr < 0) return 0;
    int q = 0;
    if (discr <= 0) {
        const f32 tt = (-b / a) * d.z + p.z;
        if (0 <= tt && tt <= wLength) {
            t[0] = (-b / a) * invDLength;
            return 1;
        }
    } else {
        const f32 root = std::sqrt(discr);
        f32 s = (-b - root) * (1.0f / a);
        f32 tt = s * d.z + p.z;

        if (0 <= tt && tt <= wLength) {
            t[0] = s * invDLength;
            q = 1;
        }

        s = (-b + std::sqrt(discr)) * (1.0f / a);
        tt = s * d.z + p.z;
        if (0 <= tt && tt <= wLength) {
            t[q] = s * invDLength;
            q++;
        }

        if (q == 2) return 2;
    }

    // Bottom hemisphere
    b = p.z * d.z + b;
    c = p.z * p.z + c;
    discr = b * b - c;
    if (discr <= 0) {
        if (discr == 0 && -b * d.z + p.z <= 0) {
            t[q] = -b * invDLength;
            if (++q == 2) return 2;
        }
    } else {
        f32 s = -b - std::sqrt(discr);
        if (s * d.z + p.z <= 0) {
            t[q] = s * invDLength;
            if (++q == 2) return 2;
        }

        s = -b + std::sqrt(discr);
        if (s * d.z + p.z <= 0) {
            t[q] = s * invDLength;
            if (++q == 2) return 2;
        }
    }

    // Top hemisphere
    b = b - d.z * wLength;
    discr = b * b - ((wLength - p.z * 2.0f) * wLength + c);
    if (discr <= 0) {
        if (discr == 0 && wLength <= -b * d.z + p.z) {
            t[q] = -b * invDLength;
            q++;
        }
    } else {
        f32 s = -b - std::sqrt(discr);
        if (wLength <= s * d.z + p.z) {
            t[q] = s * invDLength;
            if (++q == 2) return 2;
        }

        s = -b + std::sqrt(discr);
        if (wLength <= s * d.z + p.z) {
            t[q] = s * invDLength;
            q++;
        }
    }

    return q;
}

// Segment against capsule (0xBE3EC0, WmlIntrSeg3Cap3's FindIntersection with the times returned):
// the quantity counts the times in [0, 1], but the times are left as Find returned them, unclipped.
bool findSegmentCapsule(const Segment& seg, const Capsule& capsule, int& quantity, Vec3 points[2], f32 t[2]) {
    quantity = findLineCapsule(seg.origin, seg.direction, capsule, t);
    int kept = 0;
    for (int i = 0; i < quantity; i++) {
        if (0 <= t[i] && t[i] <= 1.0f) points[kept++] = add(seg.origin, mul(t[i], seg.direction));
    }

    quantity = kept;
    return quantity > 0;
}

// The point of the segment closest to the sphere's centre (0xBCE8D0).
void closestPoint(const Segment& seg, const Sphere& sphere, Vec3& point) {
    const f32 a = Wml::squaredLength(seg.direction);
    const Vec3 w = sub(sphere.center, seg.origin);
    f32 t = Wml::dot(w, seg.direction) / a;

    if (t <= 1.0f) {
        if (t < 0) t = 0;
    } else {
        t = 1;
    }

    point = add(seg.origin, mul(t, seg.direction));
}

// Wml's FindTriSphrCoplanarIntersection (0xBBC5F0): the sphere crosses the triangle's plane with its
// centre outside, next to vertex `vertex`; picks the edge before or after it and tests that edge.
bool findTriSphereCoplanar(int vertex, const Vec3 v[3], Vec3 normal, Vec3 sideNormal, Vec3 side, const Sphere& sphere,
                           Vec3 triVelocity, Vec3 sphVelocity, f32& tFirst, f32 tMax, int& quantity, Vec3 points[6]) {
    const Vec3 diff = sub(v[vertex], sphere.center);
    if (Wml::squaredLength(diff) < sphere.radius * sphere.radius) {  // the vertex is inside the sphere: no contact
        tFirst = 0;
        return false;
    }

    const Vec3 vel = sub(sphVelocity, triVelocity);
    if (!(0 < Wml::dot(vel, diff))) return false;  // moving away
    const f32 start = Wml::dot(sideNormal, v[vertex]);
    const f32 origin = Wml::dot(sideNormal, sphere.center);
    f32 speed = Wml::dot(sideNormal, vel);

    if (speed == 0) speed = kEpsilon;
    const f32 time = (start - origin) / speed;
    const Vec3 p = add(sphere.center, mul(time, vel));
    const f32 side1 = Wml::dot(side, v[vertex]);
    const f32 point = Wml::dot(side, p);
    Segment seg;

    if (point < side1) {
        seg.origin = vertex == 0 ? v[2] : v[vertex - 1];
        seg.direction = sub(v[vertex], seg.origin);
    } else {
        seg.origin = v[vertex];
        seg.direction = sub(v[(vertex + 1) % 3], v[vertex]);
    }

    return findIntersection(seg, triVelocity, sphere, sphVelocity, tFirst, tMax, quantity, points, normal);
}

}  // namespace

f32 dot(Vec3 a, Vec3 b) {
    f32 s = 0;
    s = a.x * b.x + s;
    s = a.y * b.y + s;
    s = a.z * b.z + s;

    return s;
}

f32 squaredLength(Vec3 a) { return Wml::dot(a, a); }

f32 normalize(Vec3& a) {
    const f32 len = std::sqrt(Wml::squaredLength(a));  // 0xBBCBD0
    if (len <= kEpsilon) {
        a = {0, 0, 0};
        return 0;
    }

    const f32 inv = 1.0f / len;
    a = {a.x * inv, a.y * inv, a.z * inv};
    return len;
}

Vec3 cross(Vec3 a, Vec3 b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }

bool findSphereVertexIntersection(Vec3 vertex, const Sphere& sphere, Vec3 sphVelocity, Vec3 triVelocity, f32& tFirst,
                                  f32 tMax, int& quantity, Vec3 points[6]) {
    const Vec3 vel = sub(sphVelocity, triVelocity);
    const Vec3 d = sub(sphere.center, vertex);
    const Vec3 c = Wml::cross(d, vel);
    const f32 rSq = sphere.radius * sphere.radius;
    const f32 vSq = Wml::squaredLength(vel);

    if (!(Wml::squaredLength(c) <= rSq * vSq)) return false;  // the path passes beside the vertex
    const f32 dDotV = Wml::dot(d, vel);
    const f32 diff = Wml::squaredLength(d) - rSq;
    const f32 inv = invSqrt(std::fabs(dDotV * dDotV - vSq * diff));

    // No check of the direction: a sphere moving away gets a negative time (the exe's behaviour).
    tFirst = (diff * inv) / (1.0f - dDotV * inv);
    if (!(tFirst <= tMax)) return false;
    quantity = 1;
    points[0] = add(vertex, mul(tFirst, triVelocity));

    return true;
}

bool findDeepestIntersection(const Segment& seg, const Sphere& sphere, Vec3& point) {
    const Vec3 diff = sub(seg.origin, sphere.center);
    const f32 a = Wml::squaredLength(seg.direction);
    const f32 b = Wml::dot(diff, seg.direction);
    const f32 c = Wml::squaredLength(diff) - sphere.radius * sphere.radius;
    const f32 discr = b * b - a * c;

    if (!(0 <= discr)) return false;
    if (discr <= 0) {
        const f32 t = -b / a;
        if (t < 0 || 1.0f < t) return false;
        point = add(seg.origin, mul(t, seg.direction));
        return true;
    }

    const f32 root = std::sqrt(discr);
    const f32 inv = 1.0f / a;
    const f32 t0 = (-b - root) * inv;
    const f32 t1 = (-b + root) * inv;

    if (1.0f < t0 || t1 < 0) return false;
    if (t0 < 0 || !(t1 <= 1.0f)) {
        closestPoint(seg, sphere, point);
        return true;
    }

    const Vec3 p0 = add(seg.origin, mul(t0, seg.direction));
    const Vec3 p1 = add(seg.origin, mul(t1, seg.direction));
    const Vec3 sum = add(p0, p1);
    const f32 half = 1.0f / 2.0f;  // 0xBCD620: v · (1/s)

    point = {half * sum.x, half * sum.y, half * sum.z};
    return true;
}

bool findIntersection(const Segment& seg, Vec3 segVelocity, const Sphere& sphere, Vec3 sphVelocity, f32& tFirst,
                      f32 /*tMax: not tested*/, int& quantity, Vec3 points[6], Vec3 triNormal) {
    if (findDeepestIntersection(seg, sphere, points[0])) {  // overlapping the edge already
        tFirst = -1.0f;
        quantity = kEdge;
        return true;
    }

    Capsule capsule;
    capsule.origin = seg.origin;
    capsule.direction = seg.direction;
    capsule.radius = sphere.radius;
    Segment path;
    path.origin = sphere.center;
    path.direction = sub(sphVelocity, segVelocity);
    Vec3 clipped[2];
    f32 t[2] = {0, 0};
    if (!findSegmentCapsule(path, capsule, quantity, clipped, t)) return false;
    tFirst = quantity == 1 ? t[0] : (t[1] > t[0] ? t[0] : t[1]);
    const Vec3 segOrigin = add(seg.origin, mul(tFirst, segVelocity));
    const Vec3 center = add(sphere.center, mul(tFirst, sphVelocity));
    const f32 origDot = Wml::dot(seg.direction, segOrigin);
    const f32 endDot = Wml::squaredLength(seg.direction) + origDot;
    const f32 sphDot = Wml::dot(seg.direction, center);

    if (origDot <= sphDot) {
        if (sphDot <= endDot) {
            points[0] = add(segOrigin, mul((sphDot - origDot) / (endDot - origDot), seg.direction));
        } else {
            points[0] = add(segOrigin, seg.direction);
        }
    } else {
        points[0] = segOrigin;
    }

    Vec3 n = triNormal;
    Wml::normalize(n);
    quantity = -0.9f <= n.z ? 1 : kEdge;  // an edge of an up-facing triangle (E1 × E0 points down)
    return true;
}

bool findIntersection(const Triangle& tri, Vec3 triVelocity, const Sphere& sphere, Vec3 sphVelocity, f32& tFirst,
                      f32 tMax, int& quantity, Vec3 points[6]) {
    const Vec3 v[3] = {tri.origin, add(tri.origin, tri.edge0), add(tri.origin, tri.edge1)};
    const Vec3 e[3] = {sub(v[1], v[0]), sub(v[2], v[1]), sub(v[0], v[2])};
    tFirst = 0;
    Vec3 n = Wml::cross(e[1], e[0]);
    const f32 nDotC = Wml::dot(n, sphere.center);
    const f32 normRadiusSq = Wml::squaredLength(n) * sphere.radius * sphere.radius;
    const f32 nDotT = Wml::dot(n, v[0]);
    const f32 dist = nDotC - nDotT;
    const Vec3 exn[3] = {Wml::cross(e[0], n), Wml::cross(e[1], n), Wml::cross(e[2], n)};

    auto edge = [&](int i) {
        Segment seg{v[i], e[i]};
        return findIntersection(seg, triVelocity, sphere, sphVelocity, tFirst, tMax, quantity, points, n);
    };

    if (normRadiusSq < dist * dist) {
        // The sphere doesn't touch the triangle's plane
        const Vec3 vel = sub(sphVelocity, triVelocity);
        Wml::normalize(n);
        Vec3 spherePoint;
        if (nDotC > nDotT) {
            if (!(Wml::dot(vel, n) < 0)) return false;  // moving away
            spherePoint = sub(sphere.center, mul(sphere.radius, n));
        } else {
            if (!(0 < Wml::dot(vel, n))) return false;
            spherePoint = add(sphere.center, mul(sphere.radius, n));
        }

        const f32 time = (Wml::dot(n, v[0]) - Wml::dot(n, spherePoint)) / Wml::dot(n, vel);
        const Vec3 at = add(spherePoint, mul(time, vel));
        bool inside[3];

        for (int i = 0; i < 3; i++) inside[i] = Wml::dot(exn[i], v[i]) <= Wml::dot(exn[i], at);
        if (!inside[0]) {
            if (!inside[1]) {
                if (!inside[2]) return false;
                return findSphereVertexIntersection(v[1], sphere, sphVelocity, triVelocity, tFirst, tMax, quantity,
                                                    points);
            }

            if (!inside[2])
                return findSphereVertexIntersection(v[0], sphere, sphVelocity, triVelocity, tFirst, tMax, quantity,
                                                    points);
            return edge(0);
        }

        if (!inside[1]) {
            if (!inside[2])
                return findSphereVertexIntersection(v[2], sphere, sphVelocity, triVelocity, tFirst, tMax, quantity,
                                                    points);
            return edge(1);
        }

        if (!inside[2]) return edge(2);
        if (!(time <= tMax)) return false;
        tFirst = time;
        quantity = 1;
        points[0] = add(at, mul(time, triVelocity));

        return true;
    }

    // The sphere touches the plane now
    bool inside[3];
    for (int i = 0; i < 3; i++) inside[i] = 0 <= Wml::dot(exn[i], sphere.center) - Wml::dot(exn[i], v[i]);
    if (!inside[0]) {
        if (!inside[1]) {
            if (!inside[2]) return false;
            return findTriSphereCoplanar(1, v, n, exn[1], e[1], sphere, triVelocity, sphVelocity, tFirst, tMax,
                                         quantity, points);
        }

        if (!inside[2])
            return findTriSphereCoplanar(0, v, n, exn[0], e[0], sphere, triVelocity, sphVelocity, tFirst, tMax,
                                         quantity, points);
        return edge(0);
    }

    if (!inside[1]) {
        if (!inside[2])
            return findTriSphereCoplanar(2, v, n, exn[2], e[2], sphere, triVelocity, sphVelocity, tFirst, tMax,
                                         quantity, points);
        return edge(1);
    }

    if (!inside[2]) return edge(2);

    // The centre is over the face: LyN's code 666 (Wml returns no intersection here). The point is
    // the centre projected onto the plane.
    Vec3 unit = n;
    Wml::normalize(unit);
    const Vec3 top = add(sphere.center, mul(sphere.radius, unit));
    const f32 a = Wml::dot(unit, v[0]);
    const f32 b = Wml::dot(unit, top);

    tFirst = -1.0f;
    quantity = kEmbedded;
    points[0] = add(top, mul(a - b, unit));
    return true;
}

}  // namespace LyN::Math::Wml
