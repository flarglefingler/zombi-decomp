#include "MotionLibrary/Queries/Rays.h"

namespace LyN::MotionLibrary {

f32 bringRayNear(const RayDescriptor& r, f32 e, RayDescriptor& out) {
    // 0x8EF8B0 / 0x8EF1D0, in their order
    const Vec3 o = r.origin, d = r.dir;
    const f32 oo = (o.x * o.x + o.y * o.y) + o.z * o.z;
    const f32 far = e * 10.0f;

    if (!(oo >= far * far)) {
        out = r;
        return 0.0f;
    }

    const f32 s = -((d.x * o.x + d.y * o.y) + d.z * o.z);
    f32 a = s - e;
    if (-a >= 0.0f) a = 0.0f;  // (COMISS −a, 0; JB keeps a)
    f32 b = s + e;
    if (!(r.length - b >= 0.0f)) b = r.length;
    out.origin = {o.x + d.x * a, o.y + d.y * a, o.z + d.z * a};
    out.dir = d;
    out.length = b - a;

    return a;
}

}  // namespace LyN::MotionLibrary
