#include "K3D/Occluder/OccluderFile.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "CRuntime/Msvcr110.h"

// OccluderFile (source): the .occ file and the welded convex hull.
//   parseOccluder, OccluderFile::hull / volume / worldPolygon / registers   the occluder modifier (0x7606C0, 0x7607B0)
//   planeThrough3, planeAlongDirection, convexHull                           0xB72850, 0xB72780, 0xB72F10 (the base library's)
// Was: occluder_file.cpp, hull.cpp. Specified in docs/formats/world.md (Occluders); this unit is built with
// -ffp-contract=off (scalar SSE, as the exe) and the hull is compared to the exe bit for bit by
// tools/occluder_golden.py. `convexHull` is the exe's one routine (0xB72F10) and stays whole.

namespace LyN::K3D {

namespace {

// 0x63EBC0: the modifier header's flag that makes the modifier render
constexpr u32 kModifierRenderFlag = 4;

// A triangle has three points: a polygon of fewer is empty (0xB72F10), and a triangle never registers (0x7606C0)
constexpr int kTrianglePointCount = 3;

}  // namespace

OccluderFile parseOccluder(const LyN::Resource::Resource& resource) {
    resource.expectTag("OCC");
    LyN::Resource::Reader reader(resource.data());
    OccluderFile file;
    file.header = readModifierHeader(reader);

    // The body (0x764720 is the destructor, 0x760A20 the copy: a byte count at +0x30 and its vec3 at +0x2C)
    const u8 count = reader.readU8();
    file.points.resize(count);
    for (Gear::Vec3& point : file.points) {
        point.x = reader.readF32();
        point.y = reader.readF32();
        point.z = reader.readF32();
    }

    return file;
}

std::vector<Gear::Vec3> OccluderFile::hull() const { return convexHull(points, kPolygonWeld); }

ObjectVolume OccluderFile::volume() const {
    // 0x7607B0: the box starts as the first welded point (min and max), 0x75FF90 grows it by the others;
    // with no points it is all zeros. 0xB6ECF0 makes the box volume of it.
    const std::vector<Gear::Vec3> welded = hull();
    Gear::Vec3 lowest{};
    Gear::Vec3 highest{};

    if (!welded.empty()) {
        lowest = highest = welded[0];
        for (size_t i = 1; i < welded.size(); i++) {
            const Gear::Vec3& point = welded[i];
            f32 lowX = point.x;
            f32 lowY = point.y;
            f32 lowZ = point.z;

            if (0.0f <= lowX - lowest.x) lowX = lowest.x;
            if (0.0f <= lowY - lowest.y) lowY = lowest.y;
            if (0.0f <= lowZ - lowest.z) lowZ = lowest.z;
            lowest = {lowX, lowY, lowZ};
            f32 highX = point.x;
            f32 highY = point.y;
            f32 highZ = point.z;

            if (0.0f <= highest.x - highX) highX = highest.x;
            if (0.0f <= highest.y - highY) highY = highest.y;
            if (0.0f <= highest.z - highZ) highZ = highest.z;
            highest = {highX, highY, highZ};
        }
    }

    ObjectVolume boxVolume;
    boxVolume.kind = ObjectVolume::Kind::Box;
    boxVolume.center = (lowest + highest) * 0.5f;
    boxVolume.half = (highest - lowest) * 0.5f;

    return boxVolume;
}

std::vector<Gear::Vec3> OccluderFile::worldPolygon(const Gear::Mat4& world) const {
    std::vector<Gear::Vec3> polygon;
    for (const Gear::Vec3& point : hull()) {
        // 0x479230: x = p.y * m[1][0] + p.x * m[0][0] + p.z * m[2][0], ... (rows of the matrix are the axes)
        const f32 x = point.y * world.m[4] + point.x * world.m[0] + point.z * world.m[8];
        const f32 y = world.m[1] * point.x + world.m[5] * point.y + world.m[9] * point.z;
        const f32 z = world.m[2] * point.x + world.m[6] * point.y + world.m[10] * point.z;

        polygon.push_back({x + world.m[12], y + world.m[13], z + world.m[14]});
    }

    return polygon;
}

bool OccluderFile::registers(bool objectRendered) const {
    return objectRendered && (header.flags & kModifierRenderFlag) != 0 && hull().size() > kTrianglePointCount;
}

namespace {

using Gear::Vec3;

// 0x498B10: out = a x b
Vec3 cross3(const Vec3& a, const Vec3& b) {
    Vec3 product;
    product.y = b.x * a.z - a.x * b.z;
    product.z = b.y * a.x - a.y * b.x;
    product.x = a.y * b.z - b.y * a.z;

    return product;
}

// 0x498C00: a zero length gives the zero vector
void normalize3(Vec3& vector) {
    const f32 len = std::sqrt(vector.x * vector.x + vector.y * vector.y + vector.z * vector.z);
    if (len != 0.0f) {
        const f32 inv = 1.0f / len;
        vector = {inv * vector.x, inv * vector.y, inv * vector.z};
    } else {
        vector = {0, 0, 0};
    }
}

// 0x479410
f32 distance3(const Vec3& a, const Vec3& b) {
    const f32 z = (a.z - b.z) * (a.z - b.z);
    return std::sqrt((a.y - b.y) * (a.y - b.y) + (a.x - b.x) * (a.x - b.x) + z);
}

struct Plane4 {
    Vec3 n;
    f32 w = 0;
};

// 0x47E050: the normal n and -(p . n) with the products summed y, x, z
Plane4 planeAt(const Vec3& point, const Vec3& normal) {
    Plane4 plane;
    plane.n = normal;
    plane.w = -(point.y * normal.y + point.x * normal.x + point.z * normal.z);
    return plane;
}

// 0x49CF00: the plane's value at a point, the products summed y, x, z, then w
f32 planeValue(const Plane4& plane, const Vec3& point) {
    return plane.n.y * point.y + plane.n.x * point.x + plane.n.z * point.z + plane.w;
}

struct SortKey {
    Vec3 point;
    f32 key;
};

// 0xB749C0: the key descending; equal keys answer -1 for either order
int compareKeys(const void* pa, const void* pb) {
    const SortKey* a = static_cast<const SortKey*>(pa);
    const SortKey* b = static_cast<const SortKey*>(pb);
    return (b->key < a->key || b->key == a->key) ? -1 : 1;
}

}  // namespace

PlaneEq planeThrough3(const Vec3& a, const Vec3& b, const Vec3& c) {
    const Vec3 edge1{b.x - a.x, b.y - a.y, b.z - a.z};
    const Vec3 edge2{c.x - a.x, c.y - a.y, c.z - a.z};
    Vec3 normal = cross3(edge1, edge2);

    normalize3(normal);
    PlaneEq plane;
    plane.n[0] = normal.x;
    plane.n[1] = normal.y;
    plane.n[2] = normal.z;
    plane.d = -(normal.x * a.x + normal.y * a.y + normal.z * a.z);

    return plane;
}

PlaneEq planeAlongDirection(const Vec3& start, const Vec3& end, const Vec3& direction) {
    const Vec3 edge{end.x - start.x, end.y - start.y, end.z - start.z};
    Vec3 normal = cross3(edge, direction);

    normalize3(normal);
    PlaneEq plane;
    plane.n[0] = normal.x;
    plane.n[1] = normal.y;
    plane.n[2] = normal.z;
    plane.d = -(normal.x * start.x + normal.y * start.y + normal.z * start.z);

    return plane;
}

// 0xB72F10 (the whole routine, one function as the exe's): weld, centre, plane normal, flatten, in-plane axes, sort by
// angle (qsort, 0xB749C0), the start point, and the removal of every point that does not turn with its neighbours.
std::vector<Vec3> convexHull(const std::vector<Vec3>& points, f32 weld) {
    std::vector<Vec3> hull = points;
    const u16 givenCount = u16(points.size());
    u16 count = givenCount;

    // The weld: a point within `weld` of an earlier one goes
    for (u16 i = 0; i < count; i++) {
        u16 j = u16(i + 1);
        while (j < count) {
            if (weld <= distance3(hull[i], hull[j])) {
                j++;
            } else {
                hull.erase(hull.begin() + j);
                count--;
            }
        }
    }

    if (givenCount < kTrianglePointCount) return {};
    hull.resize(count);

    // The centre
    Vec3 sum{0, 0, 0};
    for (u16 i = 0; i < count; i++) sum = {sum.x + hull[i].x, sum.y + hull[i].y, sum.z + hull[i].z};
    const f32 inv = 1.0f / f32(count);
    const Vec3 centre{sum.x * inv, sum.y * inv, sum.z * inv};

    // The plane normal: the edge normals about the centre, added with the sign of agreeing with the sum
    Vec3 normal{0, 0, 0};
    for (u16 i = 0; i < count; i++) {
        const PlaneEq edgePlane = planeThrough3(centre, hull[i], hull[(i + 1u) % count]);
        if (normal.x * edgePlane.n[0] + normal.y * edgePlane.n[1] + normal.z * edgePlane.n[2] < 0.0f)
            normal = {normal.x - edgePlane.n[0], normal.y - edgePlane.n[1], normal.z - edgePlane.n[2]};
        else
            normal = {normal.x + edgePlane.n[0], normal.y + edgePlane.n[1], normal.z + edgePlane.n[2]};
    }

    normalize3(normal);
    const Plane4 plane = planeAt(centre, normal);

    // Flattened onto it (0x4BC970: p += n * -distance)
    for (u16 i = 0; i < count; i++) {
        const f32 distance = planeValue(plane, hull[i]);
        const f32 step = -distance;
        hull[i] = {hull[i].x + plane.n.x * step, hull[i].y + plane.n.y * step, hull[i].z + plane.n.z * step};
    }

    // The in-plane axes: U towards the first point, V = U x n
    Vec3 axisU{hull[0].x - centre.x, hull[0].y - centre.y, hull[0].z - centre.z};
    normalize3(axisU);
    Vec3 axisV = cross3(axisU, plane.n);
    normalize3(axisV);

    // The angle key about the centre, from the cosine against U, split by the side of V
    std::vector<SortKey> keys(count);
    for (u16 i = 0; i < count; i++) {
        keys[i].point = hull[i];
        Vec3 offset{hull[i].x - centre.x, hull[i].y - centre.y, hull[i].z - centre.z};
        normalize3(offset);
        if (offset.x * axisV.x + offset.y * axisV.y + offset.z * axisV.z < 0.0f)
            keys[i].key = offset.x * axisU.x + offset.y * axisU.y + offset.z * axisU.z + 1.0f;
        else
            keys[i].key = -1.0f - (offset.x * axisU.x + offset.y * axisU.y + offset.z * axisU.z);
    }

    LyN::CRuntime::qsort(keys.data(), count, sizeof(SortKey), compareKeys);
    for (u16 i = 0; i < count; i++) hull[i] = keys[i].point;

    // The start: least along U, then least along V
    u16 start = 0;
    for (u16 i = 0; i < count; i++) {
        const Vec3& best = hull[start];
        const Vec3& candidate = hull[i];
        const f32 bestAlongU = axisU.x * best.x + axisU.y * best.y + axisU.z * best.z;
        const f32 candidateAlongU = axisU.x * candidate.x + axisU.y * candidate.y + axisU.z * candidate.z;

        if (bestAlongU <= candidateAlongU) {
            if (candidateAlongU == bestAlongU) {
                const f32 bestAlongV = axisV.x * best.x + axisV.y * best.y + axisV.z * best.z;
                const f32 candidateAlongV = axisV.x * candidate.x + axisV.y * candidate.y + axisV.z * candidate.z;
                if (candidateAlongV < bestAlongV) start = i;
            }
        } else {
            start = i;
        }
    }

    // Every point that does not turn with its neighbours goes; the walk restarts at 0
    for (u16 i = start; u32(i) < u32(count) + u32(start) && count > 0; i++) {
        const u16 first = u16(i % count);
        const u16 middle = u16((i + 1u) % count);
        const u16 last = u16((i + 2u) % count);
        const Vec3 chord{hull[last].x - hull[first].x, hull[last].y - hull[first].y, hull[last].z - hull[first].z};
        Vec3 side = cross3(chord, plane.n);

        normalize3(side);
        const Plane4 sidePlane = planeAt(hull[first], side);
        if (planeValue(sidePlane, hull[middle]) <= 0.0f) {
            hull.erase(hull.begin() + middle);
            count--;
            i = 0;
        }
    }

    hull.resize(count);
    return hull;
}

}  // namespace LyN::K3D
