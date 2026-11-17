#include "Zones/ZoneWorld.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "Motion/PhysicsWorld.h"
#include "Motion/PhysicsBody.h"
#include "Motion/PhysicsEntity.h"
#include "Objects/GameObject.h"
#include "World/QueryFilters.h"
#include "Zones/ZoneModifier.h"
#include "Gear/Logging/Trace.h"

namespace LyN::Zones {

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
