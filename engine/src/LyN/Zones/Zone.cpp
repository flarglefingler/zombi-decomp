#include "Zones/Zone.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Math/Trmatrix.h"
#include "Motion/PhysicsWorld.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Objects/GameObject.h"
#include "World/WorldNatives.h"
#include "Zones/ZoneModifier.h"
#include "Gear/Logging/Trace.h"

// Zone (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   zone.cpp                           (no class of its own)
//   ZoneWorld.cpp                      (no class of its own)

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

namespace {
// Tools: ZD_ZONE_TRACE=<text> prints, to stderr, each query of the zones whose object's key (8 hex digits) contains
// the text ("1" every zone): the physics frame it ran in (the steps done), the zone's body and object positions
// (the body is where the last pre-frame left it) and the pairs the library's step left for it, per report
// {state, the other's object key}. For tools/check_zone_pairs.py
void trace(const Modifier& zone, const LyN::Motion::PhysicsBody& body) {
    const char* filter = Gear::traceText(Gear::Channel::Zone);
    if (!filter || !zone.owner()) return;
    char key[16];
    std::snprintf(key, sizeof key, "%08X", zone.owner()->key());
    if (std::strcmp(filter, "1") != 0 && !std::strstr(key, filter)) return;
    const Gear::Vec3 at = body.position();
    const Gear::Mat4& m = zone.owner()->matrix;
    Gear::trace(Gear::Channel::Zone, "zone-query %s frame %u body %.4f,%.4f,%.4f object %.4f,%.4f,%.4f reports", key,
                LyN::Motion::Physics::instance() ? LyN::Motion::Physics::instance()->frame() : 0u, at.x, at.y, at.z,
                m.at(0, 3), m.at(1, 3), m.at(2, 3));
    for (size_t i = 0; i < body.overlapCount(); i++) {
        const LyN::Motion::OverlapReport& r = body.overlap(i);
        const LyN::Zones::Modifier* other = r.other ? r.other->entity().zone : nullptr;
        Gear::trace(Gear::Channel::Zone, " %u:%08X", r.state, other && other->owner() ? other->owner()->key() : 0u);
    }

    Gear::trace(Gear::Channel::Zone, "\n");
}
}  // namespace

template <typename F>
void World::pairs(const Modifier& zone, F f) {
    // 0x7752E0: the zone active (0x775DE0) and its shape wrapper there (0x75D330). The reports of body 0 (vt+0x28(0)'s
    // +0x6C, count +0x70), each but type 3 (a deactivated body): the report's other body's modifier (vt+0x20) and
    // object (vt+0x14), kept when the object is active (0x602FE0) and passes the object and modifier filters
    // (0x63CDB0, 0x63CBF0)
    LyN::Motion::PhysicsEntity* entity = zone.entity();
    if (!zone.active() || !zone.owner() || !entity || !entity->inWorld()) return;
    LyN::Motion::PhysicsBody& body = entity->body(0);
    if (body.shapes().empty()) return;
    trace(zone, body);
    const LyN::World::QueryFilters& filters = LyN::World::queryFilters();
    for (size_t i = 0; i < body.overlapCount(); i++) {
        const LyN::Motion::OverlapReport& report = body.overlap(i);
        if (report.state == 3 || !report.other) continue;
        Modifier* other = report.other->entity().zone;
        if (!other || !other->owner()) continue;
        LyN::Objects::GameObject& o = *other->owner();

        // 0x602FE0, 0x63CDB0, 0x63CBF0
        if (!(o.control & LyN::Objects::GameObject::kControlApplied) || (o.control & 0x20000000u)) continue;
        if (!filters.objectPasses(o) || !filters.modifierPasses(*other)) continue;
        if (!f(*other)) return;
    }
}

size_t World::overlapObjects(const Modifier& zone, OBJ** out, size_t max) {
    // 0x7752E0 (objects)
    if (!out) return 0;
    size_t n = 0;
    pairs(zone, [&](Modifier& other) {
        OBJ* h = other.owner();
        if (std::find(out, out + n, h) != out + n) return true;
        out[n++] = h;
        return n != max;
    });

    return n;
}

size_t World::overlapObjectsAt(const Modifier& zone, OBJ** out, size_t max) {
    // 0x7752E0 (objects, the point test before the list's)
    if (!out) return 0;
    size_t n = 0;
    pairs(zone, [&](Modifier& other) {
        LyN::Objects::GameObject& o = *other.owner();
        const Gear::Vec3 at{o.matrix.at(0, 3), o.matrix.at(1, 3), o.matrix.at(2, 3)};
        if (!zone.overlapPos(at)) return true;
        OBJ* h = other.owner();
        if (std::find(out, out + n, h) != out + n) return true;
        out[n++] = h;

        return n != max;
    });

    return n;
}

size_t World::overlapModifiers(const Modifier& zone, MDF** out, size_t max) {
    // 0x7752E0 (modifiers)
    if (!out) return 0;
    size_t n = 0;
    pairs(zone, [&](Modifier& other) {
        MDF* h = other.handle();
        if (std::find(out, out + n, h) != out + n) return true;
        out[n++] = h;
        return n != max;
    });

    return n;
}

}  // namespace LyN::Zones
