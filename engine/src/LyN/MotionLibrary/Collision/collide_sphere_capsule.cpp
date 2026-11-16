#include "MotionLibrary/Collision/collide_sphere_capsule.h"

#include "MotionLibrary/Shapes/shape_capsule.h"
#include "MotionLibrary/Shapes/shape_sphere.h"

namespace LyN::MotionLibrary {

u32 collideSphereCapsule(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& sphere = static_cast<const ShapeSphere&>(*pair.shapeA);
    const auto& capsule = static_cast<const ShapeCapsule&>(*pair.shapeB);
    const Frame fs = masked(pair.frameA), fc = masked(pair.frameB);  // 0x926A40
    const V4 zero{};
    const V4 one = V4::splat(1.0f);  // 0xD25210
    const f32 rs = sphere.radius, rc = capsule.radius;
    const f32 h = capsule.halfLength;
    const f32 low = -h, span = h + h;

    // The segment: p0 = (0, −h, 0) and d = (0, 2h, 0) through the frame, each as the exe adds the
    // zero products of the other two rows
    const V4 p0 = ((fc.r2 * zero + fc.r0 * zero) + fc.t) + V4::splat(low) * fc.r1;
    const V4 d = (fc.r2 * zero + V4::splat(span) * fc.r1) + fc.r0 * zero;
    const V4 c = fs.t;
    const V4 along = (c - p0) * d;
    const V4 numerator = along.sumYXZ();
    const V4 denominator = (d * d).sumYXZ();
    V4 t = numerator / denominator;

    t = max4(min4(t, one), zero);
    const V4 q = t * d + p0;
    const V4 toAxis = q - c;
    const V4 d2 = dot4(toAxis, toAxis);
    const f32 sum = rs + rc;

    if (!(d2.x < sum * sum)) return 0;
    const f32 threshold = sum * 1e-05f * 0.5f;
    V4 n;
    f32 separation = 0.0f;

    if (std::fabs(d2.x - 0.0f) <= threshold) {
        // The centre on the axis: a vector perpendicular to it (0x90A130), no separation
        const V4 p = perpendicular(d);
        n = (one / sqrt4(dot4(p, p))) * p;
    } else {
        separation = (sqrt4(d2) - V4::splat(sum)).x;
        n = (one / sqrt4(dot4(toAxis, toAxis))) * toAxis;
    }

    Contact& k = out[0];
    k.normal = n.xyz();
    k.separation = separation;
    k.pointA = (n * V4::splat(rs) + c).xyz();
    k.featureId = 0;
    k.pointB = (q - n * V4::splat(rc)).xyz();
    k.key = 0xFFFF0000u;

    return 1;
}

}  // namespace LyN::MotionLibrary
