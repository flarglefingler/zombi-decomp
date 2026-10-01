#include "zde/world.h"

#include <algorithm>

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

size_t World::overlapObjects(const Modifier& zone, zd_OBJ** out, size_t max) {
    // 0x7752E0
    if (!out || !zone.active() || !zone.owner()) return 0;
    core::Vec3 lo, hi;
    zone.zone().worldBox(zone.owner()->matrix, lo, hi);
    const wor::QueryFilters& filters = wor::queryFilters();
    size_t n = 0;
    for (Modifier* other : zones()) {
        // The pairs: the other active bodies whose boxes overlap this one's
        if (other == &zone || !other->active() || !other->owner()) continue;
        core::Vec3 olo, ohi;
        other->zone().worldBox(other->owner()->matrix, olo, ohi);
        if (olo.x > hi.x || lo.x > ohi.x || olo.y > hi.y || lo.y > ohi.y || olo.z > hi.z || lo.z > ohi.z) continue;
        obj::GameObject& o = *other->owner();
        // 0x602FE0, 0x63CDB0, 0x63CBF0
        if (!(o.control & obj::GameObject::kControlApplied) || (o.control & 0x20000000u)) continue;
        if (!filters.objectPasses(o) || !filters.modifierPasses(*other)) continue;
        zd_OBJ* h = &o;
        if (std::find(out, out + n, h) != out + n) continue;
        out[n++] = h;
        if (n == max) break;
    }
    return n;
}

}  // namespace zde
