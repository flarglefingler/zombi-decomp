#pragma once

#include <array>
#include <memory>
#include <vector>

#include "Pilot/Vec4.h"

// AStarNodeHashMap<AStarSearchNodeType> (0x220 bytes, constructor 0x41A460): the A*'s nodes, one
// per triangle (or navlink) the search reached, in 128 buckets, from a pool of at most 2,000
// (1,000 made up front, then 50 at a time: 0x41AEB0). Its nodes are AStarHashMapNode (0x60 bytes).
namespace LyN::Pilot {

// AStarHashMapNode<AStarSearchNodeType> (0x41AF29): a triangle (or navlink) the search reached
// and the point it reaches it at, the fanning's apex.
struct AStarNode {
    Vec4 pos;                  // +0: the point (in the mesh's frame)
    Vec4 posWorld;             // +0x10
    u32 vertex = 0xFFFFFFFF;   // +0x20: (mesh index << 16) | the vertex the point is, 0xFFFF in the low half when
                               // it isn't one
    u32 pointTri = 0xFFFFFFFF; // +0x24: the triangle the point was placed for
    u32 tri = 0xFFFFFFFF;      // +0x28: this node's triangle (the key)
    u64 link = ~u64(0);        // +0x30: a link node's link
    u32 extra[2] = {0xFFFFFFFF, 0xFFFFFFFF};  // +0x38, +0x3C [I: a link's side; −1 for triangles]
    AStarNode* parent = nullptr;  // +0x40
    f32 f = 0;                 // +0x44: the cost so far plus the estimate to the goal
    f32 g = 0;                 // +0x48: the cost so far (the path through the apexes)
    u16 depth = 0;             // +0x4C: how many nodes from the start, itself included
    u8 flags = 0;              // +0x4E: 1 a link node, 2 [I: set by link nodes only], 4 in the open list
    AStarNode* next = nullptr; // +0x50: the bucket's chain
};

class AStarNodeHashMap {
public:
    AStarNodeHashMap();
    ~AStarNodeHashMap();

    // 0x41A550: every node back to the pool, the buckets empty
    void reset();

    // 0x4371C0: a fresh node from the pool (null when 2,000 are in use), put at the head of the
    // bucket of `key` (a triangle's low half, 0x434D41: key & 0x7F) by the callers
    AStarNode* alloc();
    void insert(AStarNode* node, u32 key) {
        AStarNode*& head = buckets_[key & 0x7F];
        if (head) node->next = head;
        head = node;
    }

    // 0x436DF0: the triangle node of `tri`, or (`isLink`) the link node of `link`
    AStarNode* find(bool isLink, u32 tri, u64 link) const;
    u32 inUse() const { return inUse_; }  // +0x21C

    // the buckets in order, each chain from its head (0x4198F0, 0x419390 walk them so)
    const std::array<AStarNode*, 128>& buckets() const { return buckets_; }

private:
    std::array<AStarNode*, 128> buckets_{};  // +0
    std::vector<std::unique_ptr<AStarNode>> pool_;  // +0x200: grows by 50 (+0x200) up to 2,000 (+0x204)
    std::vector<AStarNode*> free_;  // +0x218, the most recently freed first
    u32 inUse_ = 0;                 // +0x21C
};

}  // namespace LyN::Pilot
