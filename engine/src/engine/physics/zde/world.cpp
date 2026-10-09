#include "zde/world.h"

#include <algorithm>

#include "motion/collision_group.h"
#include "obj/game_object.h"
#include "wor/query_filters.h"
#include "zde/modifier.h"

namespace zde {

std::vector<Modifier*>& World::zones() {
    static std::vector<Modifier*> list;
    return list;
}

void World::add(Modifier* zone) {
    auto& l = zones();
    if (std::find(l.begin(), l.end(), zone) == l.end()) l.push_back(zone);
}

void World::remove(Modifier* zone) {
    auto& l = zones();
    l.erase(std::remove(l.begin(), l.end(), zone), l.end());
}

template <typename F>
void World::pairs(const Modifier& zone, F f) {
    // 0x7752E0: the zone's body's pairs (+0x6C, count +0x70) but type 3, each of an active object
    // (0x602FE0) that passes the object and modifier filters (0x63CDB0, 0x63CBF0); `f` returns
    // false to stop
    if (!zone.active() || !zone.owner()) return;
    core::Vec3 lo, hi;
    zone.zone().worldBox(zone.owner()->matrix, lo, hi);
    const wor::QueryFilters& filters = wor::queryFilters();
    const u32 g = zone.collisionGroup();
    const u64 rules = motion::groupRules(g);
    for (Modifier* other : zones()) {
        // The pairs: the other active bodies whose boxes overlap this one's, and whose collision
        // groups pass the broadphase's filter (the library's 0x914970 with 0x88B750: each zone is
        // its own library entity, so the groups' rules alone: (A.rules & B.group) | (B.rules &
        // A.group); the zones' groups 8, 9, 10 pair only with their own, 17 with nothing,
        // docs/formats/motion.md 3, motion_library.md 8.2)
        if (other == &zone || !other->active() || !other->owner()) continue;
        const u32 og = other->collisionGroup();
        if (!((rules & (u64(1) << og)) | (motion::groupRules(og) & (u64(1) << g)))) continue;
        core::Vec3 olo, ohi;
        other->zone().worldBox(other->owner()->matrix, olo, ohi);
        if (olo.x > hi.x || lo.x > ohi.x || olo.y > hi.y || lo.y > ohi.y || olo.z > hi.z || lo.z > ohi.z) continue;
        obj::GameObject& o = *other->owner();
        // 0x602FE0, 0x63CDB0, 0x63CBF0
        if (!(o.control & obj::GameObject::kControlApplied) || (o.control & 0x20000000u)) continue;
        if (!filters.objectPasses(o) || !filters.modifierPasses(*other)) continue;
        if (!f(*other)) return;
    }
}

size_t World::overlapObjects(const Modifier& zone, zd_OBJ** out, size_t max) {
    // 0x7752E0 (objects)
    if (!out) return 0;
    size_t n = 0;
    pairs(zone, [&](Modifier& other) {
        zd_OBJ* h = other.owner();
        if (std::find(out, out + n, h) != out + n) return true;
        out[n++] = h;
        return n != max;
    });
    return n;
}

size_t World::overlapObjectsAt(const Modifier& zone, zd_OBJ** out, size_t max) {
    // 0x7752E0 (objects, the point test before the list's)
    if (!out) return 0;
    size_t n = 0;
    pairs(zone, [&](Modifier& other) {
        obj::GameObject& o = *other.owner();
        const core::Vec3 at{o.matrix.at(0, 3), o.matrix.at(1, 3), o.matrix.at(2, 3)};
        if (!zone.overlapPos(at)) return true;
        zd_OBJ* h = other.owner();
        if (std::find(out, out + n, h) != out + n) return true;
        out[n++] = h;
        return n != max;
    });
    return n;
}

size_t World::overlapModifiers(const Modifier& zone, zd_MDF** out, size_t max) {
    // 0x7752E0 (modifiers)
    if (!out) return 0;
    size_t n = 0;
    pairs(zone, [&](Modifier& other) {
        zd_MDF* h = other.handle();
        if (std::find(out, out + n, h) != out + n) return true;
        out[n++] = h;
        return n != max;
    });
    return n;
}

}  // namespace zde
