#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/KdTree.h"

// The k-d tree's walks (header: KdTree.h): 0x9132D0 (a box) and 0x913A60 (a segment) take the proxies a query meets, in
// the order the exe's walk visits them: from the node the last walk ended in (up to the first that holds the query's
// box) the ancestors' items bottom up, then the nodes down the path to the deepest node that holds the whole box (each
// one's items), then that node's subtree (0x9103E0, 0x9109F0: node, first child, second child, the nodes the query
// misses with their subtrees skipped). The box walk is here, the segment's test in KdTreeSegment.cpp.

namespace LyN::MotionLibrary {

namespace {

constexpr u16 kClothKind = 0x8003;

// 0x9132D0's test of a node: the box (the query's) is not inside it
bool outside(const Aabb& box, const Aabb& node) {
    return box.min.x < node.min.x || box.min.y < node.min.y || box.min.z < node.min.z || node.max.x < box.max.x ||
           node.max.y < box.max.y || node.max.z < box.max.z;
}

// The box walk's tests
class BoxProbe : public KdProbe {
public:
    explicit BoxProbe(const Aabb& box) : box_(box) {}

    // 0x9103E0's test of a node: the two boxes meet
    bool node(const Aabb& node) const override {
        return node.min.x <= box_.max.x && node.min.y <= box_.max.y && node.min.z <= box_.max.z &&
               box_.min.x <= node.max.x && box_.min.y <= node.max.y && box_.min.z <= node.max.z;
    }

    // The test of a static box or a proxy's box against the query's, as the walks make it (the first lane's comparison
    // with 0 or above, each other one below 0 is a miss)
    bool cell(const Aabb& cell) const override { return meets(cell); }
    bool proxy(const Aabb& proxy) const override { return meets(proxy); }

private:
    bool meets(const Aabb& other) const {
        bool hit = 0.0f <= box_.max.x - other.min.x;
        if (box_.max.y - other.min.y < 0.0f) hit = false;
        if (box_.max.z - other.min.z < 0.0f) hit = false;
        if (other.max.x - box_.min.x < 0.0f) hit = false;
        if (other.max.y - box_.min.y < 0.0f) hit = false;
        if (other.max.z - box_.min.z < 0.0f) hit = false;
        return hit;
    }

    Aabb box_;
};

}  // namespace

bool KdFilter::passes(const Body& body) const {
    // 0x8E0FC0: cloth (kind 0x8003) by the flags, then the query flags or the groups' rules
    const u16 kind = body.proxy.kind;
    if ((flags & kNoCloth) && kind == kClothKind) return false;
    if ((flags & kClothOnly) && kind != kClothKind) return false;

    if (flags & kByGroups) {
        const Proxy& proxy = body.proxy;
        const FilterMasks other{proxy.group, proxy.rules, proxy.localGroup, proxy.localRules};
        return collisionFilter(masks, other, entity == proxy.entity, proxy.flags & Proxy::LocalOnly);
    }

    return (body.proxy.queryFlags & any) != 0;
}

void KdTree::gather(u32 index, const KdFilter& filter, const KdProbe& probe, std::vector<Body*>& out) const {
    // A node's items: the movable list, then the static one unless the node's static box misses the query
    const KdNode& node = nodes_[index];
    auto collect = [&](u32 head) {
        for (u32 item = head; item != 0; item = items_[item].next) {
            Body& body = *items_[item].body;
            if (filter.passes(body) && probe.proxy(body.proxy.aabb)) out.push_back(&body);
        }
    };

    collect(node.dynamicHead);
    if (node.cell == 0 || probe.cell(cells_[node.cell].box)) collect(node.staticHead);
}

void KdTree::walk(const Aabb& box, const KdFilter& filter, const KdProbe& probe, std::vector<Body*>& out) {
    u32 start = lastNode_;
    if (start == 0 || start >= nodes_.size() || nodes_[start].flag == kFreeNode) start = 1;

    while (start != 0 && outside(box, nodes_[start].box)) start = nodes_[start].parent;
    if (start == 0) start = 1;

    for (u32 up = nodes_[start].parent; up != 0; up = nodes_[up].parent) gather(up, filter, probe, out);

    u32 node = start;
    while (nodes_[node].child[0] != 0) {
        const KdNode& current = nodes_[node];
        u32 next;
        if (!outside(box, nodes_[current.child[0]].box))
            next = current.child[0];
        else if (!outside(box, nodes_[current.child[1]].box))
            next = current.child[1];
        else
            break;

        gather(node, filter, probe, out);
        node = next;
    }

    lastNode_ = node;

    // 0x9103E0 / 0x9109F0: the subtree of `node`, the walk's own order
    const u32 stop = nodes_[node].parent;
    u32 current = node;
    u32 previous = 0;
    bool entering = true;
    while (current != stop) {
        const KdNode& at = nodes_[current];
        u32 next;
        if (entering) {
            previous = current;
            if (probe.node(at.box)) {
                gather(current, filter, probe, out);
                next = at.child[0] != 0 ? at.child[0] : at.parent;
                entering = at.child[0] != 0;
            } else {
                next = at.parent;
                entering = false;
            }
        } else {
            const bool fromSecond = previous == at.child[1];
            next = fromSecond ? at.parent : at.child[1];
            entering = !fromSecond;
            previous = current;
        }

        current = next;
    }
}

void KdTree::walkBox(const Aabb& box, const KdFilter& filter, std::vector<Body*>& out) {
    walk(box, filter, BoxProbe(box), out);
}

}  // namespace LyN::MotionLibrary
