#include "NodeNetwork/natives.h"

#include <algorithm>

#include "NodeNetwork/modifier.h"

namespace LyN::NodeNetwork {
namespace {
Modifier* of(MDF* m) { return LyN::Objects::modifierOf<Modifier>(m, kComponent); }
}  // namespace

i64 NET_GetNodeCount(MDF* m) {
    const Modifier* n = of(m);
    return n ? i64(n->count()) : 0;
}

OBJ* NET_NodeGetObj(MDF* m, i64 rank) {
    const Modifier* n = of(m);
    return n && rank >= 0 ? n->nodeObject(size_t(rank)) : nullptr;
}

void NET_NodeGetPos(MDF* m, i64 rank, Gear::Vec3* out) {
    if (!out) return;
    OBJ* o = NET_NodeGetObj(m, rank);
    *out = o ? o->posGet() : Gear::Vec3{};
}

i64 NET_ShortPathDijkstra(MDF* m, i32* out, i64 capacity, i64, i64 start, i64 end) {
    const Modifier* n = of(m);
    if (!n || !out || capacity <= 0 || start < 0 || end < 0) return 0;
    const std::vector<i32> path = n->shortestPath(size_t(start), size_t(end));
    const size_t count = std::min(path.size(), size_t(capacity));

    // 0x7E5B90 walks the predecessor chain back from the destination; 0x1014C3D0 reads this
    // array from the last rank to the first when it builds the crossing's object list.
    for (size_t i = 0; i < count; i++) out[i] = path[path.size() - 1 - i];
    return i64(count);
}
}  // namespace LyN::NodeNetwork
