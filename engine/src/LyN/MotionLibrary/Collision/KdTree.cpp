#include "MotionLibrary/Collision/KdTree.h"

#include <algorithm>
#include <cstring>

#include "MotionLibrary/Body.h"

// The k-d tree's nodes, items, the proxies' joining and leaving, and the update with its refit (header: KdTree.h).
// 0x911400 / 0x8E2610 the constructor, 0x912070 add, 0x9154B0 remove, 0x916A60 update, 0x8E3B90 refit,
// 0x9160C0 the refit of a node, 0x914E50 / 0x914D60 an item's move, 0x912300 the re-home of one node.

namespace LyN::MotionLibrary {

namespace {

constexpr u32 kRoot = 1;

// The first update's tree is built over the flat list: each node keeps its proxies when it holds few
constexpr u32 kJobDepth = 2;       // 0x8E3B90 passes 2: the jobs take the nodes two levels down
constexpr u32 kWholeSubtree = 0x7FFFFFFF;

bool inside(const Aabb& inner, const Aabb& outer) {
    // 0x914E80: comiss each pair, a NaN counts as outside
    return inner.min.x >= outer.min.x && inner.min.y >= outer.min.y && inner.min.z >= outer.min.z &&
           outer.max.x >= inner.max.x && outer.max.y >= inner.max.y && outer.max.z >= inner.max.z;
}

f32 component(const Vec3& v, u32 axis) { return axis == 1 ? v.x : axis == 2 ? v.y : v.z; }

}  // namespace

KdTree::KdTree() {
    // 0x911400: the arrays start with the "none" entries, 64 cells chained (the first one taken), the first node the root (0x912220 over
    // +-FLT_MAX, its balance mark 1)
    items_.resize(1);
    nodes_.resize(1);
    cells_.resize(64);
    for (u32 i = 0; i < 64; i++) cells_[i].next = i + 1 < 64 ? i + 2 : 0;
    freeCell_ = 2;  // 0x911400 takes the first cell for itself (index 0 is "none"): the free list starts at the second

    constexpr f32 kMax = 3.4028235e38f;
    const u32 root = newNode({{-kMax, -kMax, -kMax}, {kMax, kMax, kMax}}, 0);
    nodes_[root].flag = 1;
}

u32 KdTree::newNode(const Aabb& box, u32 parent) {
    // 0x912220: the free list's first node, else the next one; the plane, children and lists cleared, the balance mark
    // left as it was (a free node's 0x3A94)
    u32 index = freeNode_;
    if (index == 0) {
        index = u32(nodes_.size());
        nodes_.emplace_back();
    } else {
        freeNode_ = nodes_[index].parent;
    }

    KdNode& node = nodes_[index];
    node.box = box;
    node.cell = 0;
    node.axis = 0;
    node.split = 0;
    node.staticHead = 0;
    node.staticCount = 0;
    node.child[0] = node.child[1] = 0;
    node.parent = parent;
    node.dynamicHead = 0;
    node.dynamicCount = 0;
    return index;
}

void KdTree::freeNode(u32 index) {
    // 0x9130B0: its cell back, the mark 0x3A94, the node on the free list (the last one shrinks the array)
    KdNode& node = nodes_[index];
    if (node.cell != 0) giveCell(node.cell);

    node.flag = kFreeNode;
    if (index != nodes_.size() - 1) {
        node.parent = freeNode_;
        freeNode_ = index;
    } else {
        nodes_.pop_back();
    }
}

u32 KdTree::newItem() {
    u32 index = freeItem_;
    if (index == 0) {
        index = u32(items_.size());
        items_.emplace_back();
    } else {
        freeItem_ = items_[index].previous;
    }

    return index;
}

void KdTree::freeItem(u32 index) {
    // 0x9153B0's end
    items_[index].body = nullptr;
    if (index != items_.size() - 1) {
        items_[index].previous = freeItem_;
        freeItem_ = index;
    } else {
        items_.pop_back();
    }
}

u32 KdTree::findNode(const Aabb& box, u32 node) const {
    // 0x915BD0: down while the box lies on one side of the plane (the larger side at or beyond it), else where it is
    const KdNode* current = &nodes_[node];
    u32 child = current->child[0];
    if (child == 0) return node;

    for (;;) {
        u32 next = child;
        const f32 high = component(box.max, current->axis);
        if (current->split < high) {
            const f32 low = component(box.min, current->axis);
            if (low < current->split) return node;

            next = current->child[1];
        }

        node = next;
        current = &nodes_[node];
        child = current->child[0];
        if (child == 0) return node;
    }
}

void KdTree::add(Body& body) {
    if (built_) {
        insert(body);
        return;
    }

    // 0x911F30: the proxy joins the flat list, in the order of the serials (the order the exe's proxies were made in and
    // joined; the engine's level objects join in its own load order, OT-0024)
    auto place = flat_.end();
    while (place != flat_.begin() && (*(place - 1))->proxy.serial > body.proxy.serial) --place;
    flat_.insert(place, &body);
}

void KdTree::insert(Body& body) {
    // 0x911E10: the item at the head of the list of the node the box fits
    const u32 index = newItem();
    body.proxy.treeItem = index;

    const u32 node = findNode(body.proxy.aabb, kRoot);
    KdItem& item = items_[index];
    item.body = &body;
    item.previous = 0;
    item.node = node;

    KdNode& target = nodes_[node];
    u32& head = body.proxy.movable() ? target.dynamicHead : target.staticHead;
    u32& count = body.proxy.movable() ? target.dynamicCount : target.staticCount;
    item.next = head;
    items_[head].previous = index;
    head = index;
    count++;

    if (!body.proxy.movable()) mergeStatic(node, body);
}

void KdTree::remove(Body& body) {
    if (!built_) {
        // 0x9154B0: the flat list's last proxy takes its place
        auto found = std::find(flat_.begin(), flat_.end(), &body);
        if (found == flat_.end()) return;

        *found = flat_.back();
        flat_.pop_back();
        return;
    }

    // 0x9153B0
    const u32 index = body.proxy.treeItem;
    body.proxy.treeItem = 0xFFFFFFFF;
    if (index == 0 || index >= items_.size() || items_[index].body != &body) return;

    const KdItem item = items_[index];
    items_[item.previous].next = item.next;
    items_[item.next].previous = item.previous;

    KdNode& node = nodes_[item.node];
    if (node.dynamicHead == index) node.dynamicHead = item.next;
    if (node.staticHead == index) node.staticHead = item.next;

    if (body.proxy.movable()) {
        node.dynamicCount--;
    } else {
        node.staticCount--;
        if (node.cell != 0) rebuildCell(item.node);
    }

    freeItem(index);
}

void KdTree::moveItem(u32 index, u32 target) {
    // 0x914D60: the item out of its node's list, at the head of the target's
    counts_.moves++;
    KdItem& item = items_[index];
    const u32 previous = item.previous;
    const u32 next = item.next;
    items_[previous].next = next;
    items_[next].previous = previous;

    KdNode& from = nodes_[item.node];
    KdNode& to = nodes_[target];
    const bool movable = item.body->proxy.movable();
    u32& fromHead = movable ? from.dynamicHead : from.staticHead;
    u32& fromCount = movable ? from.dynamicCount : from.staticCount;
    u32& toHead = movable ? to.dynamicHead : to.staticHead;
    u32& toCount = movable ? to.dynamicCount : to.staticCount;

    if (fromHead == index) fromHead = next;
    fromCount--;
    items_[toHead].previous = index;
    item.previous = 0;
    item.next = toHead;
    item.node = target;
    toHead = index;
    toCount++;

    if (!movable) mergeStatic(target, *item.body);
}

void KdTree::ascendItem(u32 index, u32 root) {
    // 0x914E50: up from the item's node while its box is not inside; a move that passed the job's root waits
    const Body& body = *items_[index].body;
    u32 node = items_[index].node;
    bool passed = false;

    while (!inside(body.proxy.aabb, nodes_[node].box)) {
        passed = passed || node == root;
        node = nodes_[node].parent;
    }

    const u32 target = findNode(body.proxy.aabb, node);
    if (passed)
        waiting_.push_back({index, target});
    else
        moveItem(index, target);
}

void KdTree::refit(u32 index, u32 root, u32 depth) {
    // 0x9160C0: the children first, then the node's own items; at depth 0 the node waits for a job (vt+0x5C)
    if (depth == 0) {
        jobs_.push_back(index);
        return;
    }

    if (nodes_[index].child[0] != 0) {
        const u32 first = nodes_[index].child[0];
        const u32 second = nodes_[index].child[1];
        refit(first, root, depth - 1);
        refit(second, root, depth - 1);
    }

    for (int pass = 0; pass < 2; pass++) {
        // the static list only when a static proxy moved (+0x25 bit 1), then the movable one
        const bool staticList = pass == 0;
        if (staticList && !(dirty_ & 2)) continue;

        bool movedStatic = false;
        u32 current = staticList ? nodes_[index].staticHead : nodes_[index].dynamicHead;
        while (current != 0) {
            const u32 next = items_[current].next;
            Body& body = *items_[current].body;
            bool process;

            if (!body.proxy.movable()) {
                process = body.proxy.movedStep == step_;
                movedStatic = movedStatic || process;
            } else {
                process = (body.proxy.state & Proxy::kSleepStateMask) != 2;
            }

            if (process) {
                const KdNode& node = nodes_[index];
                if (!inside(body.proxy.aabb, node.box)) {
                    ascendItem(current, root);
                } else if (node.child[0] != 0) {
                    const f32 high = component(body.proxy.aabb.max, node.axis);
                    u32 into = 0;
                    if (!(node.split >= high)) {
                        if (component(body.proxy.aabb.min, node.axis) >= node.split) into = node.child[1];
                    } else {
                        into = node.child[0];
                    }

                    if (into != 0) moveItem(current, findNode(body.proxy.aabb, into));
                }
            }

            current = next;
        }

        if (movedStatic) rebuildCell(index);
    }
}

void KdTree::refitAll() {
    // 0x8E3B90: the top two levels in this thread, then the jobs (0x8E3B30) one after the other, then the moves that
    // waited
    jobs_.clear();
    waiting_.clear();
    refit(kRoot, kRoot, kJobDepth);
    waiting_.clear();  // (0x8E3B90 resets the wait list's count after the first pass)

    for (size_t i = 0; i < jobs_.size(); i++) refit(jobs_[i], jobs_[i], kWholeSubtree);

    for (const Move& move : waiting_) moveItem(move.item, move.node);
    waiting_.clear();
}

void KdTree::rehome(u32 index) {
    // 0x912300: every item of the node to the node its box fits (up when it left the node's box, down into the
    // child that holds it)
    for (int pass = 0; pass < 2; pass++) {
        bool movedStatic = false;
        u32 current = pass == 0 ? nodes_[index].staticHead : nodes_[index].dynamicHead;
        while (current != 0) {
            const u32 next = items_[current].next;
            const Body& body = *items_[current].body;
            movedStatic = movedStatic || (!body.proxy.movable() && body.proxy.movedStep == step_);

            const KdNode& node = nodes_[index];
            if (!inside(body.proxy.aabb, node.box)) {
                ascendItem(current, kRoot);
            } else if (node.child[0] != 0) {
                const f32 high = component(body.proxy.aabb.max, node.axis);
                u32 into = node.child[0];
                bool stay = false;
                if (node.split < high) {
                    if (component(body.proxy.aabb.min, node.axis) < node.split)
                        stay = true;
                    else
                        into = node.child[1];
                }

                if (!stay) moveItem(current, findNode(body.proxy.aabb, into));
            }

            current = next;
        }

        if (movedStatic) rebuildCell(index);
    }
}

void KdTree::update(u32 step) {
    // 0x916A60
    if (built_ && !dirty_) return;

    step_ = step;
    if (!built_) {
        if (!flat_.empty()) build(kRoot, flat_.data(), u32(flat_.size()), 0);

        const u32 depths = balance(kRoot);
        depth_ = u16(std::max<u32>(depths >> 16, depths & 0xFFFF) + 1);
        flat_.clear();
        built_ = true;
    }

    if (dirty_) {
        refitAll();
        maintain(kRoot);
        const u32 depths = balance(kRoot);
        depth_ = u16(std::max<u32>(depths >> 16, depths & 0xFFFF) + 1);
        dirty_ = 0;
    }
}

void KdTree::dump(std::vector<u32>& words) const {
    // The check's words: each node but the free ones (its fields, the cell's box, the proxies of its two lists in
    // order), then each item (its links)
    auto bits = [](f32 value) {
        u32 word;
        std::memcpy(&word, &value, 4);
        return word;
    };
    auto serial = [](const KdItem& item) { return item.body->proxy.serial; };

    for (u32 index = 1; index < nodes_.size(); index++) {
        const KdNode& node = nodes_[index];
        if (node.flag == kFreeNode) continue;

        words.insert(words.end(),
                     {index, node.parent, bits(node.box.min.x), bits(node.box.min.y), bits(node.box.min.z),
                      bits(node.box.max.x), bits(node.box.max.y), bits(node.box.max.z), node.child[0], node.child[1],
                      bits(node.split), node.axis, node.dynamicCount, node.staticCount, node.flag, node.cell});
        if (node.cell != 0) {
            const Aabb& box = cells_[node.cell].box;
            words.insert(words.end(), {bits(box.min.x), bits(box.min.y), bits(box.min.z), bits(box.max.x),
                                       bits(box.max.y), bits(box.max.z)});
        }

        for (u32 head : {node.dynamicHead, node.staticHead}) {
            for (u32 item = head; item != 0; item = items_[item].next) words.push_back(serial(items_[item]));
            words.push_back(0);
        }
    }

    for (u32 index = 1; index < items_.size(); index++) {
        const KdItem& item = items_[index];
        if (!item.body) continue;

        words.insert(words.end(), {index, serial(item), item.previous, item.next, item.node});
    }
}

}  // namespace LyN::MotionLibrary
