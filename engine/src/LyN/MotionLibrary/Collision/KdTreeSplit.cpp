#include <algorithm>
#include <cstdlib>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/KdTree.h"

// The k-d tree's splits and its balance (header: KdTree.h): the plane a leaf splits at (0x9126B0 with the centre
// 0x912910), the split itself (0x915E10), the collapse of an emptied leaf (0x915710), the pass over the tree that
// does both (0x916420), the rotations (0x914F30, 0x915AC0, 0x9159B0).

namespace LyN::MotionLibrary {

namespace {

constexpr u32 kRoot = 1;
constexpr u32 kSplitsAbove = 3;  // 0x916494: a leaf holding more than three proxies splits

f32 component(const Vec3& v, u32 axis) { return axis == 1 ? v.x : axis == 2 ? v.y : v.z; }

void setComponent(Vec3& v, u32 axis, f32 value) {
    if (axis == 1)
        v.x = value;
    else if (axis == 2)
        v.y = value;
    else if (axis == 3)
        v.z = value;
}

// 0x912910: the mean of the boxes' centres, each axis the sum of the minima and the sum of the maxima, added and
// divided by twice the count (the sums in the order of the array, in float)
Vec3 centre(Body* const* bodies, u32 count) {
    Vec3 sumMin{0, 0, 0};
    Vec3 sumMax{0, 0, 0};
    f32 twice = 0;
    for (u32 i = 0; i < count; i++) {
        const Aabb& box = bodies[i]->proxy.aabb;
        sumMin = {sumMin.x + box.min.x, sumMin.y + box.min.y, sumMin.z + box.min.z};
        sumMax = {sumMax.x + box.max.x, sumMax.y + box.max.y, sumMax.z + box.max.z};
        twice = twice + 2.0f;
    }

    return {(sumMax.x + sumMin.x) / twice, (sumMax.y + sumMin.y) / twice, (sumMax.z + sumMin.z) / twice};
}

}  // namespace

u32 KdTree::chooseAxis(Body* const* bodies, u32 count, f32& split) {
    // 0x9126B0: per axis the proxies wholly below the centre, wholly above it and across it; an axis can split when
    // it has some below and some above; the one with the fewest across wins, the more even one of equals, the lower
    // axis of the rest
    const Vec3 mean = centre(bodies, count);
    const f32 centreOf[3] = {mean.x, mean.y, mean.z};
    i32 below[3] = {0, 0, 0};
    i32 above[3] = {0, 0, 0};
    i32 across[3] = {0, 0, 0};

    for (u32 i = 0; i < count; i++) {
        const Aabb& box = bodies[i]->proxy.aabb;
        for (u32 axis = 0; axis < 3; axis++) {
            const f32 low = component(box.min, axis + 1);
            const f32 high = component(box.max, axis + 1);
            if (centreOf[axis] < high) {
                if (low < centreOf[axis])
                    across[axis]++;
                else
                    above[axis]++;
            } else {
                below[axis]++;
            }
        }
    }

    bool usable[3];
    u32 score[3];
    u32 imbalance[3];
    for (u32 axis = 0; axis < 3; axis++) {
        usable[axis] = below[axis] != 0 && above[axis] != 0;
        imbalance[axis] = u32(std::abs(below[axis] - above[axis]));
        score[axis] = (usable[axis] ? 0u : 0x80000000u) + u32(across[axis]);
    }

    if (!usable[0] && !usable[1] && !usable[2]) return 0;

    u32 axis;
    if (score[1] < score[0] || (score[1] <= score[0] && imbalance[1] < imbalance[0])) {
        axis = score[1] <= score[2] && (score[1] < score[2] || imbalance[1] <= imbalance[2]) ? 2 : 3;
    } else {
        axis = score[0] <= score[2] && (score[0] < score[2] || imbalance[0] <= imbalance[2]) ? 1 : 3;
    }

    split = centreOf[axis - 1];
    return axis;
}

void KdTree::maintain(u32 index) {
    // 0x916420: below first (the left subtree again while a collapse changed which child is the left), then the node:
    // an emptied leaf collapses into its sibling, a leaf over the limit splits
    u32 child = nodes_[index].child[0];
    if (child != 0) {
        bool leaf = false;
        for (;;) {
            maintain(child);
            const u32 now = nodes_[index].child[0];
            if (now == 0) {
                leaf = true;
                break;
            }

            const bool changed = child != now;
            child = now;
            if (!changed) break;
        }

        if (!leaf) maintain(nodes_[index].child[1]);
    }

    const KdNode& node = nodes_[index];
    if (node.child[0] != 0) return;

    const u32 held = node.dynamicCount + node.staticCount;
    if (held == 0) {
        if (index != kRoot) collapse(index);
    } else if (held > kSplitsAbove) {
        split(index);
    }
}

void KdTree::split(u32 index) {
    // 0x915E10: the plane from the proxies of both lists (the movable ones first), two empty children, and the proxies
    // that lie on one side move into it; the ones across the plane stay
    std::vector<Body*> bodies;
    for (u32 head : {nodes_[index].dynamicHead, nodes_[index].staticHead}) {
        for (u32 item = head; item != 0; item = items_[item].next) bodies.push_back(items_[item].body);
    }

    f32 plane = 0;
    const u32 axis = chooseAxis(bodies.data(), u32(bodies.size()), plane);
    if (axis == 0) return;

    counts_.splits++;
    const Aabb box = nodes_[index].box;
    const u32 first = newNode(box, index);
    const u32 second = newNode(box, index);
    nodes_[index].child[0] = first;
    nodes_[index].child[1] = second;
    nodes_[index].axis = axis;
    nodes_[index].split = plane;
    setComponent(nodes_[first].box.max, axis, plane);
    setComponent(nodes_[second].box.min, axis, plane);

    for (u32 head : {nodes_[index].dynamicHead, nodes_[index].staticHead}) {
        u32 item = head;
        while (item != 0) {
            const u32 next = items_[item].next;
            const Aabb& proxy = items_[item].body->proxy.aabb;
            const f32 low = component(proxy.min, axis);
            const f32 high = component(proxy.max, axis);
            u32 into = first;
            if (high <= plane || (into = second, plane <= low)) moveItem(item, into);
            item = next;
        }
    }

    rebuildCell(index);
}

void KdTree::propagateBounds(u32 index) {
    // 0x9164B0: the node's box and plane into its children's boxes, down the tree
    for (;;) {
        const KdNode node = nodes_[index];
        nodes_[node.child[0]].box = node.box;
        setComponent(nodes_[node.child[0]].box.max, node.axis, node.split);
        nodes_[node.child[1]].box = node.box;
        setComponent(nodes_[node.child[1]].box.min, node.axis, node.split);

        if (nodes_[node.child[0]].child[0] != 0) propagateBounds(node.child[0]);

        index = node.child[1];
        if (nodes_[index].child[0] == 0) return;
    }
}

void KdTree::collapse(u32 index) {
    // 0x915710: an emptied leaf goes, its sibling's proxies, children and plane become its parent's
    const u32 parent = nodes_[index].parent;
    u32 sibling = nodes_[parent].child[0];
    if (index == sibling) sibling = nodes_[parent].child[1];

    counts_.collapses++;
    const u32 siblingStatics = nodes_[sibling].staticCount;
    KdNode& up = nodes_[parent];
    KdNode& other = nodes_[sibling];

    if (other.staticHead != 0 || other.dynamicHead != 0) {
        // 0x914C00 for each list: the sibling's list before the parent's, every item's node the parent
        auto splice = [&](u32& fromHead, u32& intoHead, u32& fromCount, u32& intoCount) {
            if (fromCount == 0) return;

            items_[fromHead].node = parent;
            const u32 oldHead = intoHead;
            intoHead = fromHead;
            fromHead = 0;
            u32 tail = intoHead;
            for (u32 next = items_[intoHead].next; next != 0; next = items_[tail].next) {
                tail = next;
                items_[tail].node = parent;
            }

            items_[oldHead].previous = tail;
            items_[tail].next = oldHead;
            intoCount += fromCount;
            fromCount = 0;
        };

        splice(other.dynamicHead, up.dynamicHead, other.dynamicCount, up.dynamicCount);
        splice(other.staticHead, up.staticHead, other.staticCount, up.staticCount);
    }

    if (siblingStatics != 0) rebuildCell(parent);

    const u32 first = other.child[0];
    const u32 second = other.child[1];
    up.child[0] = first;
    up.child[1] = second;
    up.axis = other.axis;
    up.split = other.split;
    nodes_[index].parent = 0;
    other.parent = 0;
    nodes_[first].parent = parent;
    nodes_[second].parent = parent;
    other.child[0] = other.child[1] = 0;
    freeNode(sibling);
    freeNode(index);

    if (first != 0) {
        propagateBounds(parent);

        // 0x914C80: each item of the parent's lists that lies on one side of the plane into that child's list
        for (u32 head : {nodes_[parent].dynamicHead, nodes_[parent].staticHead}) {
            const KdNode& plane = nodes_[parent];
            const u32 axis = plane.axis;
            const f32 split = plane.split;
            const u32 childOne = plane.child[0];
            const u32 childTwo = plane.child[1];

            for (u32 item = head; item != 0;) {
                const u32 next = items_[item].next;
                const Aabb& box = items_[item].body->proxy.aabb;
                u32 target = childOne;
                bool move = true;
                if (split < component(box.max, axis)) {
                    target = childTwo;
                    move = split <= component(box.min, axis);
                }

                if (move) moveItem(item, findNode(box, target));
                item = next;
            }
        }
    }
}

u32 KdTree::balance(u32 index) {
    // 0x914F30: the depths of the two subtrees (low half: the first child's, high half: the second's), a rotation when
    // one is four deeper than the rest and its plane has the node's axis
    const bool noMovable = nodes_[index].dynamicCount == 0;
    const u32 first = nodes_[index].child[0];
    if (first == 0) {
        nodes_[index].flag = noMovable;
        return 0;
    }

    const u32 left = balance(first);
    const u32 second = nodes_[index].child[1];
    const u32 right = balance(second);
    const u32 leftLow = left & 0xFFFF, leftHigh = left >> 16, rightLow = right & 0xFFFF, rightHigh = right >> 16;

    const u32 acrossRight = std::max(rightLow, leftHigh);
    const u32 acrossLeft = std::max(leftHigh, leftLow);
    const u32 otherLeft = std::max(rightLow, acrossLeft);
    const u32 otherRight = std::max(rightHigh, acrossRight);

    u32 depths;
    if (leftLow < otherRight + 4 || nodes_[index].axis != nodes_[first].axis) {
        if (rightHigh < otherLeft + 4 || nodes_[index].axis != nodes_[second].axis) {
            const u32 low = (leftHigh < leftLow ? leftLow : leftHigh) + 1;
            const u32 high = (rightHigh < rightLow ? rightLow : rightHigh) + 1;
            depths = (low & 0xFFFF) | (high & 0xFFFF) << 16;
        } else {
            depths = rotateLeft(index, left, right);
        }
    } else {
        depths = rotateRight(index, left, right);
    }

    const bool balanced = nodes_[nodes_[index].child[0]].flag != 0 && nodes_[nodes_[index].child[1]].flag != 0;
    nodes_[index].flag = balanced ? noMovable : 0;
    return depths;
}

u32 KdTree::rotateRight(u32 index, u32 left, u32 right) {
    // 0x915AC0: the first child's first child moves up beside it, the first child takes the second as its own
    counts_.rotations++;
    const u32 low = nodes_[index].child[0];
    const u32 high = nodes_[index].child[1];
    const u32 lowFirst = nodes_[low].child[0];
    const u32 lowSecond = nodes_[low].child[1];

    nodes_[index].child[0] = lowFirst;
    nodes_[lowFirst].parent = index;
    nodes_[index].child[1] = low;
    std::swap(nodes_[low].split, nodes_[index].split);
    nodes_[low].box = nodes_[index].box;
    setComponent(nodes_[low].box.min, nodes_[index].axis, nodes_[index].split);
    nodes_[low].child[0] = lowSecond;
    nodes_[low].child[1] = high;
    nodes_[high].parent = low;
    rehome(low);
    rehome(index);

    const u32 rightDeep = std::max(right >> 16, right & 0xFFFF);
    const u32 lowDepth = left & 0xFFFF;
    const u32 highDepth = std::max(rightDeep + 1, left >> 16) + 1;
    return (lowDepth & 0xFFFF) | (highDepth & 0xFFFF) << 16;
}

u32 KdTree::rotateLeft(u32 index, u32 left, u32 right) {
    // 0x9159B0: the mirror
    counts_.rotations++;
    const u32 high = nodes_[index].child[1];
    const u32 low = nodes_[index].child[0];
    const u32 highFirst = nodes_[high].child[0];
    const u32 highSecond = nodes_[high].child[1];

    nodes_[index].child[1] = highSecond;
    nodes_[highSecond].parent = index;
    nodes_[index].child[0] = high;
    std::swap(nodes_[high].split, nodes_[index].split);
    nodes_[high].box = nodes_[index].box;
    setComponent(nodes_[high].box.max, nodes_[index].axis, nodes_[index].split);
    nodes_[high].child[1] = highFirst;
    nodes_[high].child[0] = low;
    nodes_[low].parent = high;
    rehome(high);
    rehome(index);

    const u32 leftDeep = std::max(left >> 16, left & 0xFFFF);
    const u32 lowDepth = std::max(leftDeep + 1, right & 0xFFFF) + 1;
    const u32 highDepth = right >> 16;
    return (lowDepth & 0xFFFF) | (highDepth & 0xFFFF) << 16;
}

}  // namespace LyN::MotionLibrary
