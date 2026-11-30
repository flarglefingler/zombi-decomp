#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/KdTree.h"

// The k-d tree's first build (header: KdTree.h): the flat list the proxies joined before the first update becomes a
// tree: 0x9150E0 splits the array on the plane 0x9126B0 chooses for as long as it holds more than three, 0x911A70 makes
// the items of one node (and its static box).

namespace LyN::MotionLibrary {

namespace {

constexpr u32 kSplitsAbove = 3;
constexpr u32 kDeepestWithCell = 5;  // 0x911A70: a node deeper than five levels keeps no static box
constexpr f32 kMax = 3.4028235e38f;

f32 component(const Vec3& v, u32 axis) { return axis == 1 ? v.x : axis == 2 ? v.y : v.z; }

void setComponent(Vec3& v, u32 axis, f32 value) {
    if (axis == 1)
        v.x = value;
    else if (axis == 2)
        v.y = value;
    else if (axis == 3)
        v.z = value;
}

}  // namespace

void KdTree::build(u32 node, Body** bodies, u32 count, u32 depth) {
    // 0x9150E0: the proxies wholly below the plane go to the front of the array, those wholly above to the back, and
    // those across it stay in this node
    f32 plane = 0;
    u32 axis = 0;
    if (count <= kSplitsAbove || (axis = chooseAxis(bodies, count, plane)) == 0) {
        fill(node, bodies, count, depth);
        return;
    }

    std::vector<Body*> across;
    u32 below = 0;
    u32 above = 0;
    for (u32 i = 0; i < count - above; i++) {
        Body* body = bodies[i];
        const f32 low = component(body->proxy.aabb.min, axis);
        const f32 high = component(body->proxy.aabb.max, axis);

        if (plane < high) {
            if (low < plane) {
                across.push_back(body);
            } else {
                above++;
                Body* last = bodies[count - above];
                bodies[count - above] = body;
                bodies[i] = last;
                i--;  // the one swapped in is looked at in this place
            }
        } else {
            below++;
            bodies[below - 1] = body;
        }
    }

    if (!across.empty()) fill(node, across.data(), u32(across.size()), depth);

    const Aabb box = nodes_[node].box;
    const u32 first = newNode(box, node);
    const u32 second = newNode(box, node);
    nodes_[node].child[0] = first;
    nodes_[node].child[1] = second;
    nodes_[node].axis = axis;
    nodes_[node].split = plane;
    setComponent(nodes_[first].box.max, axis, plane);
    setComponent(nodes_[second].box.min, axis, plane);

    build(first, bodies, below, depth + 1);
    build(second, bodies + count - above, above, depth + 1);
}

void KdTree::fill(u32 node, Body** bodies, u32 count, u32 depth) {
    // 0x911A70: an item for each proxy, the lists in the array's order; a node of the first levels with at least three
    // static proxies whose box is a hundredth of its own keeps a static box
    const bool wantCell = depth <= kDeepestWithCell && freeCell_ != 0;
    Vec3 minimum{kMax, kMax, kMax};
    Vec3 maximum{-kMax, -kMax, -kMax};
    u32 statics = 0;
    u32 firstMovable = 0;
    u32 firstStatic = 0;

    for (u32 i = 0; i < count; i++) {
        Body& body = *bodies[i];
        const u32 index = newItem();
        body.proxy.treeItem = index;

        KdItem& item = items_[index];
        item.body = &body;
        item.node = node;
        item.next = 0;

        KdNode& target = nodes_[node];
        if (body.proxy.movable()) {
            if (firstMovable == 0) firstMovable = index;

            item.previous = target.dynamicHead;
            if (target.dynamicHead != 0) items_[target.dynamicHead].next = index;
            target.dynamicHead = index;
            target.dynamicCount++;
        } else {
            const Aabb& proxy = body.proxy.aabb;
            if (wantCell) {
                if (proxy.min.x - minimum.x < 0.0f) minimum.x = proxy.min.x;
                if (proxy.min.y - minimum.y < 0.0f) minimum.y = proxy.min.y;
                if (proxy.min.z - minimum.z < 0.0f) minimum.z = proxy.min.z;
                if (0.0f <= proxy.max.x - maximum.x) maximum.x = proxy.max.x;
                if (0.0f <= proxy.max.y - maximum.y) maximum.y = proxy.max.y;
                if (0.0f <= proxy.max.z - maximum.z) maximum.z = proxy.max.z;
                statics++;
            }

            if (firstStatic == 0) firstStatic = index;

            item.previous = target.staticHead;
            if (target.staticHead != 0) items_[target.staticHead].next = index;
            target.staticHead = index;
            target.staticCount++;
        }
    }

    nodes_[node].staticHead = firstStatic;
    nodes_[node].dynamicHead = firstMovable;
    items_[0].previous = 0;
    items_[0].next = 0;

    if (!wantCell || statics <= 2) return;

    const Aabb& box = nodes_[node].box;
    bool worth = true;
    if (-1e9f < box.min.x && -1e9f < box.min.y && -1e9f < box.min.z && box.max.x <= 1e9f && box.max.x != 1e9f &&
        box.max.y <= 1e9f && box.max.y != 1e9f && box.max.z <= 1e9f && box.max.z != 1e9f) {
        worth = (maximum.y - minimum.y) * (maximum.x - minimum.x) * (maximum.z - minimum.z) * 100.0f <
                (box.max.y - box.min.y) * (box.max.x - box.min.x) * (box.max.z - box.min.z);
    }

    if (!worth) return;

    const u32 cell = takeCell();
    if (cell == ~0u) return;

    cells_[cell].box = {minimum, maximum};
    nodes_[node].cell = u16(cell);
}

}  // namespace LyN::MotionLibrary
