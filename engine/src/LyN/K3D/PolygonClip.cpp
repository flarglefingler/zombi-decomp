#include "K3D/PolygonClip.h"

namespace LyN::K3D {

namespace {

// 0x49CF00: the plane's value at a point, n.x x + n.y y + n.z z + d summed in that order
f32 planeValue(const PolygonPlane& plane, Gear::Vec3 point) {
    return plane[0] * point.x + plane[1] * point.y + plane[2] * point.z + plane[3];
}

}  // namespace

void clipPolygonInto(const std::vector<Gear::Vec3>& polygon, const PolygonPlane& plane, std::vector<Gear::Vec3>& out) {
    out.clear();
    if (polygon.empty()) return;

    Gear::Vec3 previous = polygon.back();
    f32 previousDistance = planeValue(plane, previous);

    for (const Gear::Vec3& current : polygon) {
        const f32 distance = planeValue(plane, current);

        if (distance * previousDistance < 0) {
            out.push_back(previous + (current - previous) * (previousDistance / (previousDistance - distance)));
        }

        if (distance <= 0) out.push_back(current);

        previous = current;
        previousDistance = distance;
    }
}

std::vector<Gear::Vec3> clipPolygonByPlanes(const std::vector<Gear::Vec3>& polygon, const PolygonPlane* planes,
                                            size_t planeCount) {
    std::vector<Gear::Vec3> current = polygon;
    std::vector<Gear::Vec3> next;

    for (size_t i = 0; i < planeCount; i++) {
        clipPolygonInto(current, planes[i], next);
        current.swap(next);
    }

    return current;
}

}  // namespace LyN::K3D
