#include "Zones/Zone.h"

#include <algorithm>
#include <cmath>

#include "Math/Trmatrix.h"

namespace LyN::Zones {

Zone parse(const LyN::Resource::Resource& resource) {
    // 0x80B220
    resource.expectTag("ZDE");
    const u32 v = resource.version();
    LyN::Resource::Reader r(resource.data());

    // The modifier header (0x6ECBB0): magic, version (3: two more bytes), flags, type, ID, the
    // prefab reference
    if (r.readU32() != 0xC0DEC0DEu) throw Gear::LoadError(".zde: no modifier header");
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
        Gear::Vec3 p;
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

bool Zone::contains(const Gear::Mat4& objectWorld, Gear::Vec3 point) const {
    const LyN::Math::TrMatrix t = LyN::Math::TrMatrix::fromMat4(objectWorld);
    const Gear::Vec3 d = point - t.t;
    Gear::Vec3 local{LyN::Math::dot(d, {t.r[0], t.r[1], t.r[2]}), LyN::Math::dot(d, {t.r[4], t.r[5], t.r[6]}),
                     LyN::Math::dot(d, {t.r[8], t.r[9], t.r[10]})};

    if (t.scaled() && !(flags & 1)) {
        const Gear::Vec3 s = LyN::Math::scaleOf(t);
        local = {local.x / s.x, local.y / s.y, local.z / s.z};
    }

    if (shape == 0) {
        const Gear::Vec3 e = local - center;
        return LyN::Math::lengthSq(e) <= radius * radius;
    }

    if (shape < 4) {
        // 0x75E6E0: the half-extents and the box's own centre
        const Gear::Vec3 half{(max.x - min.x) * 0.5f, (max.y - min.y) * 0.5f, (max.z - min.z) * 0.5f};
        const Gear::Vec3 c{center.x + half.x + min.x, center.y + half.y + min.y, center.z + half.z + min.z};
        return std::fabs(local.x - c.x) <= half.x && std::fabs(local.y - c.y) <= half.y &&
               std::fabs(local.z - c.z) <= half.z;
    }

    return false;
}

Gear::Vec3 Zone::worldCenter(const Gear::Mat4& objectWorld) const {
    // 0x75CFA0: 0x75D090 (the centre, (0, 0, 0) without a shape), through 0x75CEA0's matrix (the
    // object's, scaled unless flag 1: 0x479230), plus its translation (0x498AD0)
    if (shape >= 4) return {};
    const LyN::Math::TrMatrix t = LyN::Math::TrMatrix::fromMat4(objectWorld);
    if (t.scaled() && !(flags & 1)) return LyN::Math::mulPoint(t, center);

    return Gear::Vec3{t.t.x + center.x * t.r[0] + center.y * t.r[4] + center.z * t.r[8],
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

}  // namespace LyN::Zones
