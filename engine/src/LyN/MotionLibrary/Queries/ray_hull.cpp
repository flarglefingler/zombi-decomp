// The convex hull's ray casts (vt+0xC 0x8F6AE0, vt+0x10 0x8F6960; docs/formats/motion_library.md
// 9.3): Cyrus–Beck against its distinct face planes (+0xA8), in fractions of the ray's length; an
// entering hit needs a fraction above 0 (a ray starting inside doesn't hit), its sub-index the
// face. The flags' 0x2 (the exit) isn't transcribed: the engine's queries leave them 0.
#include "MotionLibrary/Shapes/ShapeConvex.h"

namespace LyN::MotionLibrary {

namespace {

// The clip both casts share: false when the ray leaves the hull before it enters it, or runs
// parallel outside a face's plane
struct Clip {
    f32 tEnter = 0.0f, tExit = 1.0f;
    Vec3 enterNormal;
    u32 enterFace = ~0u;

    bool run(const std::vector<FacePlane>& planes, const RayDescriptor& r, bool keepFaces) {
        const Vec3 o = r.origin;
        const Vec3 D{r.dir.x * r.length, r.dir.y * r.length, r.dir.z * r.length};
        for (u32 i = 0; i < planes.size(); i++) {
            const Vec3 n = planes[i].normal, p = planes[i].point;
            const f32 den = (n.y * D.y + n.x * D.x) + n.z * D.z;
            const f32 num = ((p.y * n.y + p.x * n.x) + p.z * n.z) - ((o.x * n.x + o.y * n.y) + o.z * n.z);

            if (den == 0.0f) {
                if (0.0f > num) return false;
                continue;
            }

            const f32 t = num / den;
            if (0.0f > den) {
                if (t > tEnter) {
                    tEnter = t;
                    if (keepFaces) {
                        enterNormal = n;
                        enterFace = i;
                    }
                }
            } else if (tExit > t) {
                tExit = t;
            }

            if (tEnter > tExit) return false;
        }

        return true;
    }
};

}  // namespace

bool ShapeConvex::castRay(const QueryRecord& q, ShapeHits& hits) const {
    // 0x8F6AE0
    Clip c;
    if (!c.run(facePlanes, q.ray, true)) return false;
    hits.clear();
    if (c.tEnter > 0.0f) {
        const Vec3 o = q.ray.origin, d = q.ray.dir;
        ShapeHit h;
        h.distance = q.ray.length * c.tEnter;
        h.normal = c.enterNormal;
        h.point = {d.x * h.distance + o.x, o.y + d.y * h.distance, o.z + d.z * h.distance};
        h.material = hitMaterial();
        h.subIndex = c.enterFace;
        hits.push_back(h);
    }

    // (the exit, with the flags' 0x2: 0x8F6D4E)
    return !hits.empty();
}

bool ShapeConvex::anyRayHit(const QueryRecord& q) const {
    // 0x8F6960
    Clip c;
    if (!c.run(facePlanes, q.ray, false)) return false;
    return (q.flags & 2) || c.tEnter > 0.0f;
}

}  // namespace LyN::MotionLibrary
