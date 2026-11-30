#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/KdTree.h"

// The k-d tree's static boxes (header: KdTree.h): a node with at least three static proxies keeps one box over them,
// so the walks skip its static list when they miss it. 0x916940 grows the box by a proxy, 0x916760 makes it again
// (or gives it back with fewer than three proxies), 0x9121E0 takes a cell from the 64 the tree owns.
// A node's `cell` index 0 means "none": the constructor takes cell 0 off the free list for itself (0x911400).

namespace LyN::MotionLibrary {

namespace {

constexpr u32 kNoCell = ~0u;
constexpr u32 kDeepestWithCell = 5;  // 0x916760: a node deeper than five levels keeps none

}  // namespace

u32 KdTree::takeCell() {
    // 0x9121E0
    if (freeCell_ == 0) return kNoCell;

    const u32 index = freeCell_ - 1;
    freeCell_ = cells_[index].next;
    return index;
}

void KdTree::giveCell(u32 cell) {
    cells_[cell].next = freeCell_;
    freeCell_ = cell + 1;
}

void KdTree::mergeStatic(u32 index, const Body& body) {
    // 0x916940: the proxy's box into the node's static box, or the box made when the third static proxy arrives
    KdNode& node = nodes_[index];
    if (node.cell == 0) {
        if (node.staticCount == 3) rebuildCell(index);
        return;
    }

    Aabb& box = cells_[node.cell].box;
    const Aabb& proxy = body.proxy.aabb;
    if (proxy.min.x - box.min.x < 0.0f) box.min.x = proxy.min.x;
    if (proxy.min.y - box.min.y < 0.0f) box.min.y = proxy.min.y;
    if (proxy.min.z - box.min.z < 0.0f) box.min.z = proxy.min.z;
    if (!(proxy.max.x - box.max.x < 0.0f)) box.max.x = proxy.max.x;
    if (!(proxy.max.y - box.max.y < 0.0f)) box.max.y = proxy.max.y;
    if (!(proxy.max.z - box.max.z < 0.0f)) box.max.z = proxy.max.z;
}

void KdTree::rebuildCell(u32 index) {
    // 0x916760
    KdNode& node = nodes_[index];
    if (node.staticCount < 3) {
        if (node.cell != 0) {
            giveCell(node.cell);
            node.cell = 0;
        }

        return;
    }

    if (node.cell == 0) {
        u32 depth = 0;
        if (index != 1) {
            u32 walk = index;
            do {
                depth++;
                walk = nodes_[walk].parent;
            } while (walk != 1);

            if (depth > kDeepestWithCell) return;
        }

        const u32 cell = takeCell();
        if (cell == kNoCell) return;

        node.cell = u16(cell);
    }

    Aabb box = items_[node.staticHead].body->proxy.aabb;
    for (u32 item = items_[node.staticHead].next; item != 0; item = items_[item].next) {
        const Aabb& proxy = items_[item].body->proxy.aabb;
        if (proxy.min.x - box.min.x < 0.0f) box.min.x = proxy.min.x;
        if (proxy.min.y - box.min.y < 0.0f) box.min.y = proxy.min.y;
        if (proxy.min.z - box.min.z < 0.0f) box.min.z = proxy.min.z;
        if (0.0f <= proxy.max.x - box.max.x) box.max.x = proxy.max.x;
        if (0.0f <= proxy.max.y - box.max.y) box.max.y = proxy.max.y;
        if (0.0f <= proxy.max.z - box.max.z) box.max.z = proxy.max.z;
    }

    cells_[node.cell].box = box;
}

}  // namespace LyN::MotionLibrary
