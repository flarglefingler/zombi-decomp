#include "net/modifier.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <queue>

#include "core/log.h"
#include "res/resource.h"
#include "wor/objects.h"

namespace net {

std::unique_ptr<Modifier> Modifier::load(const big::Library& library, u32 fileKey, u32 objectKey) {
    auto bytes = library.read(fileKey);
    if (!bytes) throw core::LoadError("NET: missing file");
    const res::Resource resource(std::move(*bytes));
    resource.expectTag("NET");
    res::Reader r(resource.data());
    if (r.readU32() != 0xC0DEC0DEu) throw core::LoadError("NET: no modifier header");
    const u16 modifierVersion = r.readU16();
    if (modifierVersion == 3) r.skip(2);
    r.skip(4 + 2 + 2 + 4);  // flags, component type, ID, prefab key
    const u32 count = r.readU32();
    if (count > 4096) throw core::LoadError("NET: too many nodes");
    std::vector<Node> nodes;
    nodes.reserve(count);
    for (u32 i = 0; i < count; i++) {
        const size_t offset = r.pos();
        Node n;
        n.objectKey = resource.keyAt(offset, r.readU32());
        const u32 links = r.readU32();
        if (links > count) throw core::LoadError("NET: too many links on node");
        for (u32 j = 0; j < links; j++) {
            const Link l{r.readU32(), r.readU32()};
            if (l.rank >= count) throw core::LoadError("NET: link outside node list");
            n.links.push_back(l);
        }
        nodes.push_back(std::move(n));
    }
    if (r.remaining() != 16) throw core::LoadError("NET: unexpected footer size");
    return std::make_unique<Modifier>(fileKey, objectKey, std::move(nodes));
}

zd_OBJ* Modifier::nodeObject(size_t rank) const {
    const Node* n = node(rank);
    if (!n || !owner()) return nullptr;
    if (n->objectKey == owner()->key()) return owner();
    return owner()->world().levelObject(n->objectKey);
}

std::vector<i32> Modifier::shortestPath(size_t start, size_t end) const {
    if (start >= nodes_.size() || end >= nodes_.size()) return {};
    // 0x7E5B90: expand directed node links by increasing path cost. The engine adds the
    // Euclidean distance between the node objects (0x478EA0); its L1 destination term
    // orders the queue but does not change the shortest route. The shipped ladder NETs
    // have one directed 0 -> 1 link.
    struct Visit { f32 cost; size_t rank; };
    auto farther = [](const Visit& a, const Visit& b) { return a.cost > b.cost; };
    std::priority_queue<Visit, std::vector<Visit>, decltype(farther)> queue(farther);
    std::vector<f32> distance(nodes_.size(), std::numeric_limits<f32>::infinity());
    std::vector<i32> previous(nodes_.size(), -1);
    distance[start] = 0.0f;
    previous[start] = i32(start);
    queue.push({0.0f, start});
    while (!queue.empty()) {
        const Visit v = queue.top();
        queue.pop();
        if (v.cost != distance[v.rank]) continue;
        if (v.rank == end) break;
        zd_OBJ* a = nodeObject(v.rank);
        if (!a) continue;
        const core::Vec3 pa = a->zd_PosGet();
        for (const Link& l : nodes_[v.rank].links) {
            zd_OBJ* b = nodeObject(l.rank);
            if (!b) continue;
            const core::Vec3 pb = b->zd_PosGet();
            const f32 dx = pb.x - pa.x, dy = pb.y - pa.y, dz = pb.z - pa.z;
            const f32 cost = v.cost + std::sqrt(dx * dx + dy * dy + dz * dz);
            if (cost < distance[l.rank]) {
                distance[l.rank] = cost;
                previous[l.rank] = i32(v.rank);
                queue.push({cost, l.rank});
            }
        }
    }
    if (previous[end] < 0) return {};
    std::vector<i32> path;
    for (i32 at = i32(end); at != i32(start); at = previous[size_t(at)]) path.push_back(at);
    path.push_back(i32(start));
    std::reverse(path.begin(), path.end());
    return path;
}

}  // namespace net
