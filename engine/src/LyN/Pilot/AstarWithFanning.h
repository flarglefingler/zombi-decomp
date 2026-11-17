#pragma once

#include <array>
#include <memory>
#include <vector>

#include "Pilot/NavLinks.h"
#include "Pilot/PathRequest.h"
#include "Pilot/Geometry.h"
#include "Gear/Types.h"

// AstarWithFanning (header): Pilot's A* over the navmesh triangles. Below, in this order: the node the search
// makes (AStarNode: a triangle or a navlink with the point it is reached at), the node map that owns the nodes
// (AStarNodeHashMap: 128 buckets over a pool of at most 2,000), the open list (AStarOpenList: the nodes still to
// expand, in increasing f) and the search itself (AStarWithFanning, the Pathfinder's +4).
// Specified in docs/formats/nav.md 3.4 and 3.7.
// Was: AstarWithFanning.h (AStarWithFanning), AstarNodeHashMap.h (AStarNode, AStarNodeHashMap),
//      AstarOpenList.h (AStarOpenList).

namespace LyN::Pilot {

class NavMesh;
class NavMeshManager;
struct Triangle;
struct AStarNode;

// AStarNodeHashMap<AStarSearchNodeType> (0x220 bytes, constructor 0x41A460): the A*'s nodes, one
// per triangle (or navlink) the search reached, in 128 buckets, from a pool of at most 2,000
// (1,000 made up front, then 50 at a time: 0x41AEB0). Its nodes are AStarHashMapNode (0x60 bytes).
// AStarHashMapNode<AStarSearchNodeType> (0x41AF29): a triangle (or navlink) the search reached
// and the point it reaches it at, the fanning's apex.
struct AStarNode {
    static constexpr u32 kNone = 0xFFFFFFFF;  // "no vertex / triangle / link side" in the id fields below (-1)

    Vec4 pos;                  // +0: the point (in the mesh's frame)
    Vec4 posWorld;             // +0x10
    u32 vertex = kNone;        // +0x20: (mesh index << 16) | the vertex the point is, 0xFFFF in the low half when
                               // it isn't one
    u32 pointTri = kNone;      // +0x24: the triangle the point was placed for
    u32 tri = kNone;           // +0x28: this node's triangle (the key)
    u64 link = ~u64(0);        // +0x30: a link node's link
    u32 extra[2] = {kNone, kNone};  // +0x38, +0x3C [I: a link's side; −1 for triangles]
    AStarNode* parent = nullptr;  // +0x40
    f32 f = 0;                 // +0x44: the cost so far plus the estimate to the goal
    f32 g = 0;                 // +0x48: the cost so far (the path through the apexes)
    u16 depth = 0;             // +0x4C: how many nodes from the start, itself included
    u8 flags = 0;              // +0x4E: 1 a link node, 2 [I: set by link nodes only], 4 in the open list
    AStarNode* next = nullptr; // +0x50: the bucket's chain
};

class AStarNodeHashMap {
public:
    static constexpr u32 kBucketCount = 128;              // +0..0x1FF: the buckets, a power of two
    static constexpr u32 kBucketMask = kBucketCount - 1;  // 0x7F: a key's bucket is key & 0x7F (0x434D41)

    AStarNodeHashMap();
    ~AStarNodeHashMap();

    // 0x41A550: every node back to the pool, the buckets empty
    void reset();

    // 0x4371C0: a fresh node from the pool (null when 2,000 are in use), put at the head of the
    // bucket of `key` (a triangle's low half, 0x434D41: key & 0x7F) by the callers
    AStarNode* alloc();
    void insert(AStarNode* node, u32 key) {
        AStarNode*& head = buckets_[key & kBucketMask];
        if (head) node->next = head;
        head = node;
    }

    // 0x436DF0: the triangle node of `tri`, or (`isLink`) the link node of `link`
    AStarNode* find(bool isLink, u32 tri, u64 link) const;
    u32 inUse() const { return inUse_; }  // +0x21C

    // the buckets in order, each chain from its head (0x4198F0, 0x419390 walk them so)
    const std::array<AStarNode*, kBucketCount>& buckets() const { return buckets_; }

private:
    std::array<AStarNode*, kBucketCount> buckets_{};  // +0
    std::vector<std::unique_ptr<AStarNode>> pool_;  // +0x200: grows by 50 (+0x200) up to 2,000 (+0x204)
    std::vector<AStarNode*> free_;  // +0x218, the most recently freed first
    u32 inUse_ = 0;                 // +0x21C
};

// AStarOpenList<AStarSearchNodeType> (0x24 bytes, constructor 0x41AB50): the nodes to expand, a
// singly linked list through an array of {node, next} slots with a free list, kept in increasing f
// by one insertion and not by the other. The search expands its head.
class AStarOpenList {
public:
    // 0x419283: emptied for a new search (its slots kept)
    void reset() {
        slots_.clear();
        free_ = -1;
        head_ = -1;
        count_ = 0;
    }

    u32 count() const { return count_; }  // +0x20

    // 0x4192D0: the head taken out (the node's in-list flag cleared)
    AStarNode* pop();

    // 0x436F10: the node (taken out first if it's in) put before the first node of f not below
    // its own, so after those of lower f and before those of equal f
    void insertSorted(AStarNode* node);

    // 0x436FA0: a node already in stays where it is (its f may have changed: it isn't moved); one
    // that isn't goes to the head, whatever its f
    void pushFrontIfAbsent(AStarNode* node);

private:
    struct Slot {
        AStarNode* node = nullptr;
        i32 next = -1;
    };

    i32 newSlot();               // 0x437040 / 0x4370C0: from the free list, else a new one
    void pushFront(AStarNode* node);
    void insertAfter(i32 after, AStarNode* node);
    void remove(AStarNode* node);  // 0x437140

    std::vector<Slot> slots_;  // +8, size +4
    i32 free_ = -1;            // +0x14
    i32 head_ = -1;            // +0x1C
    u32 count_ = 0;            // +0x20
};

// AStarWithFanning (0x50 bytes, constructor 0x418EF0; the Pathfinder's +4): Pilot's A* over the
// navmesh triangles. A node is a triangle with a point it's reached at, the apex: entering a
// neighbour, a node keeps its parent's apex while the straight line from that apex to the goal
// crosses the shared edge (or the apex is the edge's vertex), and otherwise turns at the edge's
// vertex that makes the shorter way, or at the crossing where the mask byte changes. g is the
// length of the path through the apexes, f adds the straight distance to the goal. Nodes that keep
// their parent's apex go to the head of the open list, the others by f. A triangle's navlinks are
// edges too: a link node at the near end, then the far end's triangle. The result is the corridor
// of triangles and links (docs/formats/nav.md 3.4, 3.7).
class AStarWithFanning {
public:
    explicit AStarWithFanning(const NavMeshManager& meshes) : meshes_(meshes) {}

    // 0x418FB0 with the cost filter (this[0]). 0: searched out, 1: the goal reached and its
    // corridor in `result`, 2: no path (a partial one built when the request allows it), 3: out
    // of nodes or no manager, 4: a path that couldn't be built.
    int run(const PathCostFilter& filter, const PathRequest& request, const NavIndex& start, const NavIndex& end,
            PathResult* result);

    // The nodes of the last search (tools: zd_nav prints how many it made).
    const AStarNodeHashMap& nodes() const { return nodes_; }

private:
    int init(const PathRequest& request, const NavIndex& start, const NavIndex& end, PathResult* result);
    int pushStart(const PathRequest& request, const NavIndex& start, PathResult* result);
    int step(const PathRequest& request, PathResult* result);
    int expandStart(AStarNode* node, const NavMesh& mesh, const Vec4& startPos, const PathRequest& request,
                    PathResult* result);
    int expandTriangle(AStarNode* node, const NavMesh& mesh, const PathRequest& request, PathResult* result);
    int expandEdge(AStarNode* node, const NavMesh& mesh, const Triangle& triangle, u32 edge,
                   const PathRequest& request);
    int expandLinks(AStarNode* node, const NavMesh& mesh, const PathRequest& request);
    int expandLinkNode(AStarNode* linkNode, const NavMesh& mesh);

    // 0x404120: one of a link side's points in the world (through its mesh's frame when it moves)
    Vec4 sidePoint(const NavLink::Side& side, int index) const;
    static void setApex(AStarNode* node, const Vec4& pos, const Vec4& posWorld, bool apexFlag, u32 vertex, u32 pointTri,
                        u64 link);
    bool canEnter(const AStarNode* node, const NavMesh& mesh, const Triangle& triangle, u32 next,
                  const PathRequest& request) const;
    bool areaAllows(const Triangle& from, const Triangle& to, const PathRequest& request) const;
    bool pointIsEdgeVertex(const AStarNode* node, const NavMesh& mesh, const u32 edge[2]) const;
    AStarNode* nodeFor(AStarNode* existing, u32 triangle);
    int keepApex(AStarNode* existing, AStarNode* parent, u32 next, bool apexIsVertex);
    int turnAt(AStarNode* existing, AStarNode* parent, const NavMesh& mesh, u32 next, const Vec4& point);
    int turnAtVertex(AStarNode* existing, AStarNode* parent, const NavMesh& mesh, u32 next, const u32 edge[2],
                     const Vec4& point0, const Vec4& point1);
    static void copyApex(AStarNode* to, const AStarNode* from);
    bool buildPath(PathResult* result, const AStarNode* node) const;
    bool buildPartial(PathResult* result) const;

    static constexpr u16 kNoMeshFrame = 0xFFFF;  // frameMesh_ when the goal is in the world's frame (no moving mesh)

    const NavMeshManager& meshes_;
    const PathCostFilter* filter_ = nullptr;  // +0
    u16 frameMesh_ = kNoMeshFrame;            // +4: the moving mesh whose frame the goal is in
    u32 goalTri_ = kNoTriangle;               // +0x1C
    Vec4 goalLocal_;                          // +0x20
    Vec4 goalWorld_;                          // +0x30
    AStarNodeHashMap nodes_;                  // +0x40 → +0
    AStarOpenList open_;                      // +0x40 → +4
};

}  // namespace LyN::Pilot
