#include "MotionLibrary/Collision/collide_sphere_sphere.h"

#include "MotionLibrary/Shapes/shape_sphere.h"

namespace LyN::MotionLibrary {

u32 collideSphereSphere(const CollisionPair& pair, Contact* out, u32 /*max*/) {
    const auto& a = static_cast<const ShapeSphere&>(*pair.shapeA);
    const auto& b = static_cast<const ShapeSphere&>(*pair.shapeB);
    const Frame fa = masked(pair.frameA), fb = masked(pair.frameB);  // 0x925E20
    const f32 sum = b.radius + a.radius;
    const V4 pa = fa.t, pb = fb.t;
    const V4 d = pb - pa;
    const V4 d2 = dot4(d, d);

    // The test is on the squared distance against the squared sum, so overlapping or touching
    if (!(d2.x <= sum * sum)) return 0;
    const V4 length = sqrt4(d2);
    const f32 threshold = sum * 0.5f * 1e-05f;
    V4 n{0, 0, 1, 0};  // 0xD25170 when the centres coincide
    V4 onA = pa, onB = pb;

    if (threshold < length.x) {
        n = d / length;
        onA = pa + n * V4::splat(a.radius);
        onB = pb - n * V4::splat(b.radius);
    }

    Contact& k = out[0];
    k.normal = n.xyz();

    // MINPS(length − sum, 0): +0 for a separation that is not below zero
    k.separation = min4(length - V4::splat(sum), V4{}).x;
    k.pointA = onA.xyz();
    k.featureId = 0;
    k.pointB = onB.xyz();
    k.key = 0xFFFF0000u;

    return 1;
}

}  // namespace LyN::MotionLibrary
