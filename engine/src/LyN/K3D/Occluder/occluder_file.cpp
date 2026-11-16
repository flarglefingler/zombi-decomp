#include "K3D/Occluder/occluder_file.h"

#include <algorithm>

#include "K3D/Occluder/hull.h"

namespace LyN::K3D {

OccluderFile parseOccluder(const LyN::Resource::Resource& resource) {
    resource.expectTag("OCC");
    LyN::Resource::Reader r(resource.data());
    OccluderFile f;
    f.header = readModifierHeader(r);

    // The body (0x764720 is the destructor, 0x760A20 the copy: a byte count at +0x30 and its vec3 at +0x2C)
    const u8 count = r.readU8();
    f.points.resize(count);
    for (Gear::Vec3& p : f.points) {
        p.x = r.readF32();
        p.y = r.readF32();
        p.z = r.readF32();
    }

    return f;
}

std::vector<Gear::Vec3> OccluderFile::hull() const { return convexHull(points, kPolygonWeld); }

ObjectVolume OccluderFile::volume() const {
    // 0x7607B0: the box starts as the first welded point (min and max), 0x75FF90 grows it by the others;
    // with no points it is all zeros. 0xB6ECF0 makes the box volume of it.
    const std::vector<Gear::Vec3> h = hull();
    Gear::Vec3 lo{}, hi{};
    if (!h.empty()) {
        lo = hi = h[0];
        for (size_t i = 1; i < h.size(); i++) {
            const Gear::Vec3& p = h[i];
            f32 lx = p.x, ly = p.y, lz = p.z;
            if (0.0f <= lx - lo.x) lx = lo.x;
            if (0.0f <= ly - lo.y) ly = lo.y;
            if (0.0f <= lz - lo.z) lz = lo.z;
            lo = {lx, ly, lz};
            f32 hx = p.x, hy = p.y, hz = p.z;
            if (0.0f <= hi.x - hx) hx = hi.x;
            if (0.0f <= hi.y - hy) hy = hi.y;
            if (0.0f <= hi.z - hz) hz = hi.z;
            hi = {hx, hy, hz};
        }
    }

    ObjectVolume v;
    v.kind = ObjectVolume::Kind::Box;
    v.center = (lo + hi) * 0.5f;
    v.half = (hi - lo) * 0.5f;

    return v;
}

std::vector<Gear::Vec3> OccluderFile::worldPolygon(const Gear::Mat4& world) const {
    std::vector<Gear::Vec3> out;
    for (const Gear::Vec3& p : hull()) {
        // 0x479230: x = p.y * m[1][0] + p.x * m[0][0] + p.z * m[2][0], ... (rows of the matrix are the axes)
        const f32 x = p.y * world.m[4] + p.x * world.m[0] + p.z * world.m[8];
        const f32 y = world.m[1] * p.x + world.m[5] * p.y + world.m[9] * p.z;
        const f32 z = world.m[2] * p.x + world.m[6] * p.y + world.m[10] * p.z;

        out.push_back({x + world.m[12], y + world.m[13], z + world.m[14]});
    }

    return out;
}

bool OccluderFile::registers(bool objectRendered) const {
    return objectRendered && (header.flags & 4) != 0 && hull().size() > 3;
}

}  // namespace LyN::K3D
