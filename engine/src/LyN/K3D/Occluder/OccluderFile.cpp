#include "K3D/Occluder/OccluderFile.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "CRuntime/Qsort.h"

// OccluderFile (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   occluder_file.cpp                  (no class of its own)
//   hull.cpp                           (no class of its own)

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

namespace {

using Gear::Vec3;

// 0x498B10: out = a x b
Vec3 cross3(const Vec3& a, const Vec3& b) {
    Vec3 o;
    o.y = b.x * a.z - a.x * b.z;
    o.z = b.y * a.x - a.y * b.x;
    o.x = a.y * b.z - b.y * a.z;

    return o;
}

// 0x498C00: a zero length gives the zero vector
void normalize3(Vec3& v) {
    const f32 len = std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
    if (len != 0.0f) {
        const f32 inv = 1.0f / len;
        v = {inv * v.x, inv * v.y, inv * v.z};
    } else {
        v = {0, 0, 0};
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
Plane4 planeAt(const Vec3& p, const Vec3& n) {
    Plane4 r;
    r.n = n;
    r.w = -(p.y * n.y + p.x * n.x + p.z * n.z);
    return r;
}

// 0x49CF00: the plane's value at a point, the products summed y, x, z, then w
f32 planeValue(const Plane4& pl, const Vec3& p) { return pl.n.y * p.y + pl.n.x * p.x + pl.n.z * p.z + pl.w; }

struct SortKey {
    Vec3 p;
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
    const Vec3 e1{b.x - a.x, b.y - a.y, b.z - a.z};
    const Vec3 e2{c.x - a.x, c.y - a.y, c.z - a.z};
    Vec3 n = cross3(e1, e2);

    normalize3(n);
    PlaneEq r;
    r.n[0] = n.x;
    r.n[1] = n.y;
    r.n[2] = n.z;
    r.d = -(n.x * a.x + n.y * a.y + n.z * a.z);

    return r;
}

std::vector<Vec3> convexHull(const std::vector<Vec3>& input, f32 weld) {
    std::vector<Vec3> p = input;
    const u16 given = u16(input.size());
    u16 c = given;

    // The weld: a point within `weld` of an earlier one goes
    for (u16 i = 0; i < c; i++) {
        u16 j = u16(i + 1);
        while (j < c) {
            if (weld <= distance3(p[i], p[j])) {
                j++;
            } else {
                p.erase(p.begin() + j);
                c--;
            }
        }
    }

    if (given < 3) return {};
    p.resize(c);

    // The centre
    Vec3 sum{0, 0, 0};
    for (u16 i = 0; i < c; i++) sum = {sum.x + p[i].x, sum.y + p[i].y, sum.z + p[i].z};
    const f32 inv = 1.0f / f32(c);
    const Vec3 centre{sum.x * inv, sum.y * inv, sum.z * inv};

    // The plane normal: the edge normals about the centre, added with the sign of agreeing with the sum
    Vec3 n{0, 0, 0};
    for (u16 i = 0; i < c; i++) {
        const PlaneEq e = planeThrough3(centre, p[i], p[(i + 1u) % c]);
        if (n.x * e.n[0] + n.y * e.n[1] + n.z * e.n[2] < 0.0f)
            n = {n.x - e.n[0], n.y - e.n[1], n.z - e.n[2]};
        else
            n = {n.x + e.n[0], n.y + e.n[1], n.z + e.n[2]};
    }

    normalize3(n);
    const Plane4 plane = planeAt(centre, n);

    // Flattened onto it (0x4BC970: p += n * -distance)
    for (u16 i = 0; i < c; i++) {
        const f32 d = planeValue(plane, p[i]);
        const f32 s = -d;
        p[i] = {p[i].x + plane.n.x * s, p[i].y + plane.n.y * s, p[i].z + plane.n.z * s};
    }

    // The in-plane axes: U towards the first point, V = U x n
    Vec3 u{p[0].x - centre.x, p[0].y - centre.y, p[0].z - centre.z};
    normalize3(u);
    Vec3 v = cross3(u, plane.n);
    normalize3(v);

    // The angle key about the centre, from the cosine against U, split by the side of V
    std::vector<SortKey> keys(c);
    for (u16 i = 0; i < c; i++) {
        keys[i].p = p[i];
        Vec3 w{p[i].x - centre.x, p[i].y - centre.y, p[i].z - centre.z};
        normalize3(w);
        if (w.x * v.x + w.y * v.y + w.z * v.z < 0.0f)
            keys[i].key = w.x * u.x + w.y * u.y + w.z * u.z + 1.0f;
        else
            keys[i].key = -1.0f - (w.x * u.x + w.y * u.y + w.z * u.z);
    }

    LyN::CRuntime::qsort(keys.data(), c, sizeof(SortKey), compareKeys);
    for (u16 i = 0; i < c; i++) p[i] = keys[i].p;

    // The start: least along U, then least along V
    u16 start = 0;
    for (u16 i = 0; i < c; i++) {
        const Vec3& a = p[start];
        const Vec3& b = p[i];
        const f32 sa = u.x * a.x + u.y * a.y + u.z * a.z;
        const f32 sb = u.x * b.x + u.y * b.y + u.z * b.z;

        if (sa <= sb) {
            if (sb == sa) {
                const f32 ta = v.x * a.x + v.y * a.y + v.z * a.z;
                const f32 tb = v.x * b.x + v.y * b.y + v.z * b.z;
                if (tb < ta) start = i;
            }
        } else {
            start = i;
        }
    }

    // Every point that does not turn with its neighbours goes; the walk restarts at 0
    for (u16 i = start; u32(i) < u32(c) + u32(start) && c > 0; i++) {
        const u16 a = u16(i % c), b = u16((i + 1u) % c), e = u16((i + 2u) % c);
        const Vec3 edge{p[e].x - p[a].x, p[e].y - p[a].y, p[e].z - p[a].z};
        Vec3 side = cross3(edge, plane.n);

        normalize3(side);
        const Plane4 sp = planeAt(p[a], side);
        if (planeValue(sp, p[b]) <= 0.0f) {
            p.erase(p.begin() + b);
            c--;
            i = 0;
        }
    }

    p.resize(c);
    return p;
}

}  // namespace LyN::K3D
