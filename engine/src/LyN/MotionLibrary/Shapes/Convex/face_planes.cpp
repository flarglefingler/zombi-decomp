#include "MotionLibrary/Shapes/Convex/face_planes.h"

#include <cmath>

namespace LyN::MotionLibrary {

std::vector<FacePlane> distinctFacePlanes(const Vec3* p, const HullTriangle* triangles, u16 indexCount) {
    // 0x8F9300
    std::vector<FacePlane> planes;
    for (u32 i = 0; i < indexCount; i += 3) {
        const HullTriangle& t = triangles[i / 3];
        const Vec3 a = p[t.v[0]], b = p[t.v[1]], c = p[t.v[2]];
        const Vec3 e1{b.x - a.x, b.y - a.y, b.z - a.z}, e2{c.x - a.x, c.y - a.y, c.z - a.z};
        const f32 nx = e1.y * e2.z - e1.z * e2.y;
        const f32 ny = e1.z * e2.x - e1.x * e2.z;
        const f32 nz = e1.x * e2.y - e1.y * e2.x;
        const f32 inv = 1.0f / std::sqrt((ny * ny + nx * nx) + nz * nz);
        const Vec3 n{nx * inv, ny * inv, nz * inv};
        bool known = false;

        for (const FacePlane& q : planes)
            if (std::fabs(q.normal.x - n.x) <= 1e-5f && std::fabs(q.normal.y - n.y) <= 1e-5f &&
                std::fabs(q.normal.z - n.z) <= 1e-5f) {
                known = true;
                break;
            }
        if (!known) planes.push_back({n, a});
    }

    return planes;
}

}  // namespace LyN::MotionLibrary
