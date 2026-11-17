#include "NodeNetwork/NodeNetwork.h"

#include <algorithm>

#include "Gear/Logging/Log.h"
#include "Resource/ResourceContainer.h"
#include "World/Objects.h"

// NodeNetwork (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   modifier.cpp                       (no class of its own)
//   natives.cpp                        (no class of its own)

namespace LyN::NodeNetwork {

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 fileKey, u32 objectKey) {
    auto bytes = library.read(fileKey);
    if (!bytes) throw Gear::LoadError("NET: missing file");
    const LyN::Resource::Resource resource(std::move(*bytes));
    resource.expectTag("NET");
    LyN::Resource::Reader r(resource.data());
    if (r.readU32() != 0xC0DEC0DEu) throw Gear::LoadError("NET: no modifier header");
    const u16 modifierVersion = r.readU16();
    if (modifierVersion == 3) r.skip(2);
    r.skip(4 + 2 + 2 + 4);  // flags, component type, ID, prefab key
    const u32 count = r.readU32();
    if (count > 4096) throw Gear::LoadError("NET: too many nodes");
    std::vector<Node> nodes;
    nodes.reserve(count);
    for (u32 i = 0; i < count; i++) {
        const size_t offset = r.pos();
        Node n;
        n.objectKey = resource.keyAt(offset, r.readU32());
        const u32 links = r.readU32();
        if (links > count) throw Gear::LoadError("NET: too many links on node");
        for (u32 j = 0; j < links; j++) {
            const Link l{r.readU32(), r.readU32()};
            if (l.rank >= count) throw Gear::LoadError("NET: link outside node list");
            n.links.push_back(l);
        }

        nodes.push_back(std::move(n));
    }

    if (r.remaining() != 16) throw Gear::LoadError("NET: unexpected footer size");
    return std::make_unique<Modifier>(fileKey, objectKey, std::move(nodes));
}

OBJ* Modifier::nodeObject(size_t rank) const {
    const Node* n = node(rank);
    if (!n || !owner()) return nullptr;
    if (n->objectKey == owner()->key()) return owner();
    return owner()->world().levelObject(n->objectKey);
}

std::vector<i32> Modifier::shortestPath(size_t start, size_t end) const {
    if (start >= nodes_.size() || end >= nodes_.size()) return {};
    if (start == end) return {i32(start)};

    // All 39 shipped ladder NETs have two nodes. Their route is unique when the
    // directed link exists. The three larger NETs need 0x7E5B90's full A* before
    // they can be used; do not substitute a different route chooser (T72).
    if (nodes_.size() != 2 || !nodeObject(start) || !nodeObject(end)) return {};
    for (const Link& link : nodes_[start].links)
        if (link.rank == end) return {i32(start), i32(end)};

    return {};
}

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
