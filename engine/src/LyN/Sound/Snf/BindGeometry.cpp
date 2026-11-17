#include "Sound/Snf/BindGeometry.h"

#include <algorithm>
#include <cmath>
#include <vector>

// The plane geometry of the bind shapes (BindGeometry.h): the exe's small vector routines (0x478EA0, 0x498B10,
// 0x498C00, 0x4B5CB0...) and the quad, sector and half-ellipse tests the shapes' inside tests are made of. Every
// function keeps the exe's single-precision operation order, without fused multiply-adds (CMakeLists.txt): no
// expression is factored or split, so the last bit of each result is the exe's.
// Legend of the exe's maths used below: `a`, `b`, `c`, `d` are the corners or ends a routine takes, `p` is the
// point tested, `s` and `t` are the bilinear coordinates (quadCoordinates) or the ellipse's slope (ellipseRadius).
namespace LyN::Sound::Bindgeo {

namespace {

// The exe's slack (1e-7) on the comparisons of the quad, sector and segment tests
constexpr f32 kSlack = 1e-07f;

// The length the side normal gives a null edge (a null edge's length taken as 1e-5; 0x4E9920 multiplies by the
// reciprocal)
constexpr f32 kNullEdgeLength = 1e-05f;

// The smallest quadratic coefficient / denominator quadCoordinates divides by (0x853B50)
constexpr f32 kDegenerateDivisor = 0.0001f;

// The angle past which inSector (0xBBF910) takes the sector as the reflex one
constexpr f32 kHalfTurnRadians = 3.1415927f;

}  // namespace

f32 at(const std::vector<f32>& values, size_t index) { return index < values.size() ? values[index] : 0.0f; }

Gear::Vec3 point(const SoundField::Bind& shape, size_t index) {
    return index < shape.vects.size() ? shape.vects[index] : Gear::Vec3{};
}

// 0xBBFBB0: (b − a) × (d − c) in the plane
static f32 cross2(const V3& a, const V3& b, const V3& c, const V3& d) {
    return (b.x - a.x) * (d.y - c.y) - (b.y - a.y) * (d.x - c.x);
}

bool inQuad(const V3& p, const V3& a, const V3& b, const V3& c, const V3& d) {
    // The point against each of the quad's four sides
    const f32 sideAB = cross2(p, a, p, b);
    const f32 sideBC = cross2(p, b, p, c);
    const f32 sideCD = cross2(p, c, p, d);
    const f32 sideDA = cross2(p, d, p, a);

    // Inside when every side is on the same side of the point, whichever winding the quad has
    return (-kSlack <= sideAB && -kSlack <= sideBC && -kSlack <= sideCD && -kSlack <= sideDA) ||
           (sideAB <= kSlack && sideBC <= kSlack && sideCD <= kSlack && sideDA <= kSlack);
}

f32 lengthSq(const V3& v) { return v.x * v.x + v.y * v.y + v.z * v.z; }

V3 upCross(const V3& v) {
    constexpr V3 up{0.0f, 0.0f, 1.0f};

    return {up.y * v.z - v.y * up.z, v.x * up.z - up.x * v.z, v.y * up.x - up.y * v.x};
}

V3 normalized(const V3& v) {
    const f32 length = std::sqrt(lengthSq(v));
    if (length == 0.0f) return {};

    const f32 inverseLength = 1.0f / length;

    return {inverseLength * v.x, inverseLength * v.y, inverseLength * v.z};
}

V3 normalizedUnchecked(const V3& v) {
    const f32 inverseLength = 1.0f / std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);

    return {inverseLength * v.x, inverseLength * v.y, inverseLength * v.z};
}

V3 cross(const V3& a, const V3& b) { return {a.y * b.z - b.y * a.z, a.z * b.x - b.z * a.x, a.x * b.y - b.x * a.y}; }

f32 dot(const V3& a, const V3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

f32 length2D(f32 x, f32 y) { return std::sqrt(y * y + x * x); }

f32 signedAngle(const V3& a, const V3& b) {
    const f32 product = lengthSq(a) * lengthSq(b);
    f32 cosine = 0.0f;
    if (-product < 0.0f) cosine = dot(a, b) / std::sqrt(product);

    cosine = std::clamp(cosine, -1.0f, 1.0f);
    f32 angle = std::acos(cosine);

    // The sign: which way the second vector turns from the first about z
    const V3 turn = cross(a, b);
    if (dot(turn, V3{0, 0, 1}) < 0.0f) angle = -angle;

    return angle;
}

V3 offset(const V3& p, const V3& n, f32 d) { return {p.x + n.x * d, p.y + n.y * d, p.z + n.z * d}; }

// (a null edge's length taken as 1e-5; 0x4E9920 multiplies by the reciprocal)
V3 sideNormal(const V3& from, const V3& to) {
    V3 edge{to.x - from.x, to.y - from.y, to.z - from.z};
    f32 length = std::sqrt(lengthSq(edge));
    if (length == 0.0f) length = kNullEdgeLength;

    const f32 inverseLength = length != 0.0f ? 1.0f / length : 0.0f;
    edge = {edge.x * inverseLength, edge.y * inverseLength, edge.z * inverseLength};

    return upCross(edge);
}

bool inSector(const V3& p, const V3& c, const V3& e, f32 radius, f32 angle) {
    if (!(kSlack < radius)) return false;

    const f32 dx = p.x - c.x;
    const f32 dy = p.y - c.y;
    const f32 distanceToCorner = std::sqrt(dy * dy + dx * dx);  // 0x4A6B20

    if (distanceToCorner > radius) return false;

    // A turn beyond half a circle makes the sector the reflex one: the sides' normals flip and the answer inverts
    int inside = 1;
    f32 sign = 1.0f;
    if (angle > kHalfTurnRadians || -kHalfTurnRadians > angle) {
        inside = 0;
        sign = -1.0f;
    }

    // [I] sinf / cosf are the system's (the exe's __libm_sse2_sinf / cosf, 0xAA2080 / 0xAA20CC,
    // may differ in the last bit)
    const f32 sine = std::sin(angle);
    const f32 cosine = std::cos(angle);

    // The sector's two sides from the corner: the edge, and the edge turned by the angle
    f32 edgeX = e.x - c.x;
    f32 edgeY = e.y - c.y;
    f32 turnedX = edgeX * cosine - edgeY * sine;
    f32 turnedY = edgeX * sine + edgeY * cosine;

    // A negative angle names the sides the other way round
    if (0.0f > angle) {
        std::swap(edgeX, turnedX);
        std::swap(edgeY, turnedY);
    }

    // Each side's inward normal against the point's offset
    const f32 firstNormalX = -edgeY * sign;  // the first edge's inward normal
    const f32 firstNormalY = edgeX * sign;
    const f32 secondNormalX = turnedY * sign;  // the second's
    const f32 secondNormalY = -turnedX * sign;
    const f32 firstSide = firstNormalX * dx + firstNormalY * dy;
    const f32 secondSide = secondNormalX * dx + secondNormalY * dy;

    if (firstSide < -kSlack || secondSide < -kSlack) return 1 - inside != 0;

    return inside != 0;
}

f32 distance(const V3& a, const V3& b) {
    const V3 difference{a.x - b.x, a.y - b.y, a.z - b.z};

    return std::sqrt(lengthSq(difference));
}

f32 alongFraction(const V3& p, const V3& a, const V3& b) {
    const V3 segment{b.x - a.x, b.y - a.y, b.z - a.z};
    const f32 inverseLength = 1.0f / std::sqrt(lengthSq(segment));

    return ((p.x - a.x) * segment.x * inverseLength + (p.y - a.y) * segment.y * inverseLength +
            (p.z - a.z) * segment.z * inverseLength) *
           inverseLength;
}

// 0x856A20: the half-ellipse's radius (half-axes a across, b along) in the direction of slope t
static f32 ellipseRadius(f32 a, f32 b, f32 t) {
    // [I] atanf / cosf are the system's (0xAA20A2 / 0xAA20CC)
    const f32 theta = std::atan(t);
    const f32 inverseAcrossSquared = 1.0f / (a * a);
    const f32 slopeOverAlongSquared = (t * t) / (b * b);
    const f32 radius = std::sqrt(1.0f / (inverseAcrossSquared + slopeOverAlongSquared));

    return radius / std::cos(theta);
}

f32 halfEllipse(const V3& p, const V3& a, const V3& b, const f32* depths, V3* out) {
    // The face a→b: its unit direction (in the plane), its middle and its normal
    V3 direction{b.x - a.x, b.y - a.y, 0.0f};
    const V3 middle{(a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f, 0.0f};
    const f32 inverseLength = 1.0f / std::sqrt(direction.x * direction.x + direction.y * direction.y +
                                               direction.z * direction.z);  // 0x4B5CB0

    direction = {inverseLength * direction.x, inverseLength * direction.y, inverseLength * direction.z};
    const V3 normal = upCross(direction);  // 0x4CF210 on 0xDB9350

    // The position against the face: how far across (towards the normal side) and along it, from its middle
    const V3 offsetFromMiddle{p.x - middle.x, p.y - middle.y, 0.0f - 0.0f};
    const f32 across = normal.x * offsetFromMiddle.x + normal.y * offsetFromMiddle.y + normal.z * offsetFromMiddle.z;

    if (!(0.0f <= across && across <= depths[1])) return 0.0f;

    const f32 along =
        direction.x * offsetFromMiddle.x + direction.y * offsetFromMiddle.y + direction.z * offsetFromMiddle.z;
    const f32 halfLength = distance(b, a) * 0.5f;
    const V3 onLine{middle.x + direction.x * along, middle.y + direction.y * along, 0.0f + direction.z * along};

    // Off the face's line: the ellipse of the half-axes (across depth, the along depth of its end) through the position
    if (!(std::fabs(across) <= kSlack)) {
        if (along < 0.0f && -along <= depths[0]) {
            const f32 radius = ellipseRadius(depths[1], depths[0], along / across);
            if (out) *out = -along < halfLength ? onLine : a;

            return 1.0f - std::sqrt(offsetFromMiddle.x * offsetFromMiddle.x + offsetFromMiddle.y * offsetFromMiddle.y) /
                              radius;
        }

        if (0.0f < along && along <= depths[2]) {
            const f32 radius = ellipseRadius(depths[1], depths[2], along / across);
            if (out) *out = along < halfLength ? onLine : b;

            return 1.0f - std::sqrt(offsetFromMiddle.x * offsetFromMiddle.x + offsetFromMiddle.y * offsetFromMiddle.y) /
                              radius;
        }

        return 0.0f;
    }

    // On the face's line (the ellipse's slope would divide by zero): the fraction of the along depth
    if (along < 0.0f && -along <= depths[0]) {
        if (out) *out = {middle.x, middle.y, 0.0f};

        return along / depths[0] + 1.0f;
    }

    if (0.0f < along && along <= depths[2]) {
        if (out) *out = {middle.x, middle.y, 0.0f};

        return 1.0f - along / depths[2];
    }

    return 0.0f;
}

void quadCoordinates(const V3& a, const V3& b, const V3& c, const V3& d, const V3& p, f32& s, f32& t) {
    // The point from A, the side A→B, the side A→D and the far side D→C (the quad's second edge, C = D + that)
    const f32 pointX = p.x - a.x;
    const f32 pointY = p.y - a.y;
    const f32 abX = b.x - a.x;
    const f32 abY = b.y - a.y;
    const f32 abZ = b.z - a.z;
    const f32 adX = d.x - a.x;
    const f32 adY = d.y - a.y;
    const f32 dcX = c.x - d.x;
    const f32 dcY = c.y - d.y;
    const f32 dcZ = c.z - d.z;

    // The quadratic in s: coefA s^2 + coefB s + coefC = 0
    const f32 coefA = (dcX - abX) * abY - (dcY - abY) * abX;
    const f32 coefB = ((abY * adX - abX * adY) + (dcY - abY) * pointX) - (dcX - abX) * pointY;
    const f32 coefC = pointX * adY - pointY * adX;

    if (!(std::fabs(coefA) <= kDegenerateDivisor)) {
        const f32 discriminant = coefB * coefB - coefA * 4.0f * coefC;
        const f32 root = std::sqrt(discriminant);
        const f32 rootPlus = (-coefB + root) / (coefA * 2.0f);
        const f32 rootMinus = (-coefB - root) / (coefA * 2.0f);

        // The root inside the side's 0..1, else the other
        s = rootMinus;
        if (0.0f <= rootPlus && rootPlus <= 1.0f) s = rootPlus;
    } else {
        s = -coefC / coefB;
    }

    const f32 denominator = (dcX - abX) * s + adX;
    if (!(std::fabs(denominator) <= kDegenerateDivisor)) {
        t = (pointX - s * abX) / denominator;

        return;
    }

    // the degenerate column: the ratio of the lengths along the quad's other direction
    const V3 onAB{a.x + abX * s, a.y + abY * s, a.z + abZ * s};
    const V3 onDC{d.x + dcX * s, d.y + dcY * s, d.z + dcZ * s};
    const f32 dx = p.x - onAB.x;
    const f32 dy = p.y - onAB.y;
    const f32 spanX = onDC.x - onAB.x;
    const f32 spanY = onDC.y - onAB.y;

    t = std::sqrt(dy * dy + dx * dx) / std::sqrt(spanY * spanY + spanX * spanX);  // 0x4A6B20
}

// 0x84C170: the segment a type-0 shape tests a point against
bool zeroSegment(const SoundField::Bind& shape, const V3& p, V3& start, V3& end) {
    const size_t pairs = shape.vects.size() / 2;  // +0x10, mu_VectCount
    if (pairs < 2) {
        // [I] Without a pair the exe leaves the caller's points as they were: no segment
        if (pairs == 0) return false;

        start = v3(point(shape, 0));
        end = v3(point(shape, 1));

        return true;
    }

    // The middle of the pair of points `pair`
    auto middleOf = [&](size_t pair) {
        const Gear::Vec3 first = point(shape, 2 * pair);
        const Gear::Vec3 second = point(shape, 2 * pair + 1);

        return V3{(first.x + second.x) * 0.5f, (first.y + second.y) * 0.5f, (first.z + second.z) * 0.5f};
    };

    struct Key {
        f32 distance;
        size_t index;
    };

    // Every pair keyed by the squared distance of its middle from the point
    std::vector<Key> keys;
    for (size_t i = 0; i < pairs; i++) {
        const V3 middle = middleOf(i);

        // 0x499390
        keys.push_back({(p.y - middle.y) * (p.y - middle.y) + (p.x - middle.x) * (p.x - middle.x) +
                            (p.z - middle.z) * (p.z - middle.z),
                        i});
    }

    // qsort with 0x84CAA0 (within 1e-7: equal). [I] MSVC's qsort isn't stable: equal keys keep
    // their order here
    std::stable_sort(keys.begin(), keys.end(), [](const Key& left, const Key& right) {
        return !(kSlack > std::fabs(left.distance - right.distance)) && !(0.0f <= left.distance - right.distance);
    });

    // The nearest pair
    const size_t nearest = keys[0].index;
    const Gear::Vec3 nearestStart = point(shape, 2 * nearest);
    const Gear::Vec3 nearestEnd = point(shape, 2 * nearest + 1);
    const V3 nearestDirection{nearestEnd.x - nearestStart.x, nearestEnd.y - nearestStart.y,
                              nearestEnd.z - nearestStart.z};
    const V3 nearestMiddle = middleOf(nearest);

    // The next nearest pair that faces the same way, blended in by where the point lies between the two middles
    for (size_t rank = 1; rank < pairs; rank++) {
        const size_t other = keys[rank].index;
        const Gear::Vec3 otherStart = point(shape, 2 * other);
        const Gear::Vec3 otherEnd = point(shape, 2 * other + 1);
        const V3 otherDirection{otherEnd.x - otherStart.x, otherEnd.y - otherStart.y, otherEnd.z - otherStart.z};

        if (!(0.0f <= nearestDirection.x * otherDirection.x + nearestDirection.y * otherDirection.y +
                          nearestDirection.z * otherDirection.z))
            continue;

        const f32 fraction = alongFraction(p, nearestMiddle, middleOf(other));
        if (!(0.0f <= fraction)) continue;

        // 0x4BC970: the nearest pair's points times 1 − f, plus the other's times f
        const f32 complement = 1.0f - fraction;
        start = {nearestStart.x * complement + otherStart.x * fraction,
                 nearestStart.y * complement + otherStart.y * fraction,
                 nearestStart.z * complement + otherStart.z * fraction};
        end = {nearestEnd.x * complement + otherEnd.x * fraction, nearestEnd.y * complement + otherEnd.y * fraction,
               nearestEnd.z * complement + otherEnd.z * fraction};

        return true;
    }

    start = v3(nearestStart);
    end = v3(nearestEnd);

    return true;
}

}  // namespace LyN::Sound::Bindgeo
