#pragma once

#include <vector>

#include "BigFile/Archive.h"
#include "Objects/ObjectModifier.h"
#include "Abi/Handles.h"

// NodeNetwork (header): the NET modifier (component class 5), a graph of objects, and its AI natives.
//   Link / Node           one directed edge (target rank, capacity) and one node (its object, its edges)
//   Modifier              the NET modifier: loads the graph, finds a node's object and the route between two nodes
//   NET_* natives         the four script natives of the AI function table that read it
// Docs: docs/gameplay/zombies.md (Ladders), docs/deviations.md T72 (the routes not mirrored).
// Was: modifier.h / modifier.cpp (the NET node-network modifier), natives.h / natives.cpp (the NET natives).

namespace LyN::NodeNetwork {

// NET (component class 5): the node-object graph used by Crossable_Gen. The shipped ladder
// networks have two nodes and one directed edge from the lower object to the upper one.
constexpr u32 kComponent = 5;

struct Link {
    u32 rank = 0;
    u32 capacity = 0;
};

struct Node {
    u32 objectKey = 0;
    std::vector<Link> links;
};

class Modifier final : public LyN::Objects::Modifier {
public:
    Modifier(u32 fileKey, u32 objectKey, std::vector<Node> nodes)
        : LyN::Objects::Modifier(kComponent, fileKey, objectKey), nodes_(std::move(nodes)) {}
    static std::unique_ptr<Modifier> load(const LyN::BigFile::Library& library, u32 fileKey, u32 objectKey);
    std::unique_ptr<LyN::Objects::Modifier> copy() const override { return std::make_unique<Modifier>(*this); }

    size_t count() const { return nodes_.size(); }
    const Node* node(size_t rank) const { return rank < nodes_.size() ? &nodes_[rank] : nullptr; }
    OBJ* nodeObject(size_t rank) const;
    std::vector<i32> shortestPath(size_t start, size_t end) const;

private:
    std::vector<Node> nodes_;
};

// The AI function table's natives (data/abi_map.csv): they take the NET modifier as the MDF handle.
i64 NET_GetNodeCount(MDF* network);
OBJ* NET_NodeGetObj(MDF* network, i64 rank);
void NET_NodeGetPos(MDF* network, i64 rank, Gear::Vec3* out);
i64 NET_ShortPathDijkstra(MDF* network, i32* out, i64 capacity, i64 options, i64 start, i64 end);

}  // namespace LyN::NodeNetwork
