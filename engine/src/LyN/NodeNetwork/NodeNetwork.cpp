#include "NodeNetwork/NodeNetwork.h"

#include <algorithm>

#include "Gear/Logging/Log.h"
#include "Resource/ResourceContainer.h"
#include "World/Objects.h"

// NodeNetwork (source): the NET modifier (component class 5) and the AI natives that read it.
//   Modifier::load            reads the NET file: the modifier header, then each node and its directed links
//   Modifier::nodeObject      a node's object (the modifier's owner, or an object of the world)
//   Modifier::shortestPath    the route between two nodes (the two-node ladder networks only, T72)
//   NET_* functions           NET_GetNodeCount, NET_NodeGetObj, NET_NodeGetPos, NET_ShortPathDijkstra
// Docs: docs/gameplay/zombies.md (Ladders), docs/deviations.md T72.
// Was: modifier.cpp (the NET node-network modifier), natives.cpp (the NET natives).

namespace LyN::NodeNetwork {

namespace {

// The header every modifier file starts with (0x6ECBB0): 0xC0DEC0DE, u16 version (4; a 3 has one more u16),
// u32 flags, u16 component type, u16 ID, u32 prefab key.
constexpr u32 kModifierMagic = 0xC0DEC0DEu;
constexpr u16 kModifierVersionWithExtraWord = 3;      // this version's header has two more bytes before the flags
constexpr size_t kModifierVersionExtraSize = 2;       // those two bytes
constexpr size_t kModifierHeaderRestSize = 4 + 2 + 2 + 4;  // flags, component type, ID, prefab key

// [I] A sanity limit on the node count (ours, not read from the exe): a file claiming more is refused.
constexpr u32 kMaxNodeCount = 4096;

// [I] The bytes left after the last node (a footer whose content is not read); any other size is refused.
constexpr size_t kFooterSize = 16;

Modifier* networkModifierOf(MDF* network) { return LyN::Objects::modifierOf<Modifier>(network, kComponent); }

}  // namespace

std::unique_ptr<Modifier> Modifier::load(const LyN::BigFile::Library& library, u32 fileKey, u32 objectKey) {
    auto bytes = library.read(fileKey);
    if (!bytes) throw Gear::LoadError("NET: missing file");
    const LyN::Resource::Resource resource(std::move(*bytes));
    resource.expectTag("NET");
    LyN::Resource::Reader reader(resource.data());
    if (reader.readU32() != kModifierMagic) throw Gear::LoadError("NET: no modifier header");
    const u16 modifierVersion = reader.readU16();
    if (modifierVersion == kModifierVersionWithExtraWord) reader.skip(kModifierVersionExtraSize);
    reader.skip(kModifierHeaderRestSize);  // flags, component type, ID, prefab key

    const u32 count = reader.readU32();
    if (count > kMaxNodeCount) throw Gear::LoadError("NET: too many nodes");
    std::vector<Node> nodes;
    nodes.reserve(count);
    for (u32 i = 0; i < count; i++) {
        const size_t offset = reader.pos();
        Node node;
        node.objectKey = resource.keyAt(offset, reader.readU32());
        const u32 linkCount = reader.readU32();
        if (linkCount > count) throw Gear::LoadError("NET: too many links on node");
        for (u32 j = 0; j < linkCount; j++) {
            const Link link{reader.readU32(), reader.readU32()};
            if (link.rank >= count) throw Gear::LoadError("NET: link outside node list");
            node.links.push_back(link);
        }

        nodes.push_back(std::move(node));
    }

    if (reader.remaining() != kFooterSize) throw Gear::LoadError("NET: unexpected footer size");
    return std::make_unique<Modifier>(fileKey, objectKey, std::move(nodes));
}

OBJ* Modifier::nodeObject(size_t rank) const {
    const Node* networkNode = node(rank);
    if (!networkNode || !owner()) return nullptr;
    if (networkNode->objectKey == owner()->key()) return owner();
    return owner()->world().levelObject(networkNode->objectKey);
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

i64 NET_GetNodeCount(MDF* network) {
    const Modifier* modifier = networkModifierOf(network);
    return modifier ? i64(modifier->count()) : 0;
}

OBJ* NET_NodeGetObj(MDF* network, i64 rank) {
    const Modifier* modifier = networkModifierOf(network);
    return modifier && rank >= 0 ? modifier->nodeObject(size_t(rank)) : nullptr;
}

void NET_NodeGetPos(MDF* network, i64 rank, Gear::Vec3* out) {
    if (!out) return;
    OBJ* object = NET_NodeGetObj(network, rank);
    *out = object ? object->posGet() : Gear::Vec3{};
}

i64 NET_ShortPathDijkstra(MDF* network, i32* out, i64 capacity, i64, i64 start, i64 end) {
    const Modifier* modifier = networkModifierOf(network);
    if (!modifier || !out || capacity <= 0 || start < 0 || end < 0) return 0;
    const std::vector<i32> path = modifier->shortestPath(size_t(start), size_t(end));
    const size_t count = std::min(path.size(), size_t(capacity));

    // 0x7E5B90 walks the predecessor chain back from the destination; 0x1014C3D0 reads this
    // array from the last rank to the first when it builds the crossing's object list.
    for (size_t i = 0; i < count; i++) out[i] = path[path.size() - 1 - i];
    return i64(count);
}

}  // namespace LyN::NodeNetwork
