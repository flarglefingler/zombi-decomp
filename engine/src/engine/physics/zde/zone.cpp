#include "zde/zone.h"

#include <algorithm>
#include <cmath>

#include "mth/trmatrix.h"

namespace zde {

Zone parse(const res::Resource& resource) {
    // 0x80B220
    resource.expectTag("ZDE");
    const u32 v = resource.version();
    res::Reader r(resource.data());
    // The modifier header (0x6ECBB0): magic, version (3: two more bytes), flags, type, ID, the
    // prefab reference
    if (r.readU32() != 0xC0DEC0DEu) throw core::LoadError(".zde: no modifier header");
    const u16 headerVersion = r.readU16();
    if (headerVersion == 3) r.skip(2);
    Zone z;
    z.headerFlags = r.readU32();  // mu32_Flags
    r.skip(2 + 2 + 4);            // the class, the ID, the prefab reference
    if (v != 0) {
        const u32 bitfield = r.readU32();
        if ((bitfield & 0xFF) == 0) {
            z.layer = 0;
        } else {
            u8 bit = 0;
            while (((1u << bit) & bitfield) == 0) bit++;
            z.layer = bit;
        }
        if (4 < z.layer) z.layer = 1;
    }
    u8 shape = r.readU8();
    if (v == 1) {
        if (shape == 3) shape = 2;
        if (shape == 2) shape = 1;
    }
    z.flags = r.readU8();
    z.byte35 = v < 4 ? 0 : r.readU8();
    z.designFlags = r.readU32();
    if (2 < v && v < 5) r.skip(4);
    if (4 < v) z.configIndex = r.readU32();
    z.shape = shape;  // 0x75DBD0
    auto vec3 = [&] {
        core::Vec3 p;
        p.x = r.readF32();
        p.y = r.readF32();
        p.z = r.readF32();
        return p;
    };
    if (shape == 0) {  // 0x548850
        z.radius = r.readF32();
        z.center = vec3();
        r.skip(4);
    } else if (shape < 4) {  // 0x548740
        z.min = vec3();
        z.max = vec3();
        z.center = vec3();
        r.skip(4);
    }
    if (v < 7) r.skip(4);
    if (5 < v) {
        z.affectsNavmesh = r.readU32() != 0;
        r.skip(4 + 1 + 1 + 1);  // the navmesh layer mask, area type mask, operation, priority: discarded
    }
    return z;
}

bool Zone::contains(const core::Mat4& objectWorld, core::Vec3 point) const {
    const mth::TrMatrix t = mth::TrMatrix::fromMat4(objectWorld);
    const core::Vec3 d = point - t.t;
    core::Vec3 local{mth::dot(d, {t.r[0], t.r[1], t.r[2]}), mth::dot(d, {t.r[4], t.r[5], t.r[6]}),
                     mth::dot(d, {t.r[8], t.r[9], t.r[10]})};
    if (t.scaled() && !(flags & 1)) {
        const core::Vec3 s = mth::scaleOf(t);
        local = {local.x / s.x, local.y / s.y, local.z / s.z};
    }
    if (shape == 0) {
        const core::Vec3 e = local - center;
        return mth::lengthSq(e) <= radius * radius;
    }
    if (shape < 4) {
        // 0x75E6E0: the half-extents and the box's own centre
        const core::Vec3 half{(max.x - min.x) * 0.5f, (max.y - min.y) * 0.5f, (max.z - min.z) * 0.5f};
        const core::Vec3 c{center.x + half.x + min.x, center.y + half.y + min.y, center.z + half.z + min.z};
        return std::fabs(local.x - c.x) <= half.x && std::fabs(local.y - c.y) <= half.y &&
               std::fabs(local.z - c.z) <= half.z;
    }
    return false;
}

core::Vec3 Zone::worldCenter(const core::Mat4& objectWorld) const {
    // 0x75CFA0: 0x75D090 (the centre, (0, 0, 0) without a shape), through 0x75CEA0's matrix (the
    // object's, scaled unless flag 1: 0x479230), plus its translation (0x498AD0)
    if (shape >= 4) return {};
    const mth::TrMatrix t = mth::TrMatrix::fromMat4(objectWorld);
    if (t.scaled() && !(flags & 1)) return mth::mulPoint(t, center);
    return core::Vec3{t.t.x + center.x * t.r[0] + center.y * t.r[4] + center.z * t.r[8],
                      t.t.y + center.x * t.r[1] + center.y * t.r[5] + center.z * t.r[9],
                      t.t.z + center.x * t.r[2] + center.y * t.r[6] + center.z * t.r[10]};
}

f32 Zone::size() const {
    // 0x75D390: a sphere's radius; a box's largest of (max − min)'s components
    if (shape == 0) return radius;
    if (shape >= 4) return 0.0f;
    f32 a = max.x - min.x, b = max.y - min.y;
    const f32 c = max.z - min.z;
    if (0.0f <= a - b) b = a;
    if (0.0f <= b - c) return b;
    return c;
}

void Zone::worldBox(const core::Mat4& objectWorld, core::Vec3& lo, core::Vec3& hi) const {
    const mth::TrMatrix t = mth::TrMatrix::fromMat4(objectWorld);
    const bool scale = t.scaled() && !(flags & 1);
    // A local point in the world: through the scaled axes, or the rotation alone (as `contains`)
    auto world = [&](core::Vec3 p) {
        if (scale) return mth::mulPoint(t, p);
        return core::Vec3{t.t.x + p.x * t.r[0] + p.y * t.r[4] + p.z * t.r[8], t.t.y + p.x * t.r[1] + p.y * t.r[5] + p.z * t.r[9],
                          t.t.z + p.x * t.r[2] + p.y * t.r[6] + p.z * t.r[10]};
    };
    lo = hi = world(shape == 0 ? center : core::Vec3{});
    auto grow = [&](core::Vec3 p) {
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    };
    if (shape == 0) {
        const core::Vec3 s = scale ? mth::scaleOf(t) : core::Vec3{1, 1, 1};
        const f32 r = radius * std::max({s.x, s.y, s.z});
        const core::Vec3 c = world(center);
        lo = {c.x - r, c.y - r, c.z - r};
        hi = {c.x + r, c.y + r, c.z + r};
        return;
    }
    if (shape >= 4) return;
    const core::Vec3 half{(max.x - min.x) * 0.5f, (max.y - min.y) * 0.5f, (max.z - min.z) * 0.5f};
    const core::Vec3 c{center.x + half.x + min.x, center.y + half.y + min.y, center.z + half.z + min.z};
    lo = hi = world({c.x - half.x, c.y - half.y, c.z - half.z});
    for (int i = 1; i < 8; i++)
        grow(world({c.x + ((i & 1) ? half.x : -half.x), c.y + ((i & 2) ? half.y : -half.y), c.z + ((i & 4) ? half.z : -half.z)}));
}

}  // namespace zde
