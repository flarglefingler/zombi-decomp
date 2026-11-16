#pragma once

#include <vector>

#include "Gear/Core/Types.h"

// AStarOpenList<AStarSearchNodeType> (0x24 bytes, constructor 0x41AB50): the nodes to expand, a
// singly linked list through an array of {node, next} slots with a free list, kept in increasing f
// by one insertion and not by the other. The search expands its head.
namespace LyN::Pilot {

struct AStarNode;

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

}  // namespace LyN::Pilot
