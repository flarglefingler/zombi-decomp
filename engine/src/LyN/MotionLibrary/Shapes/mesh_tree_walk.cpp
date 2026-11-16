#include <cmath>
#include <vector>

#include "MotionLibrary/Shapes/MeshTree.h"

// The tree's two walks (docs/formats/motion_library.md 8.1.1): the box walk (0x886F40 -> 0x8844D0) and
// the segment walk (0x886F60 -> 0x883BA0, or 0x8844D0 for a segment along an axis), which differ in
// the test a child's box is passed over by and in the bounds they start from; the traversal is the same.
// It works two nodes at a time (the packed code tests their four children at once): the nodes in hand
// (at most two) and the ones queued; the children that meet the query and are triangles are written
// in the order first child, second child of the first node, then the second node's; the ones that are
// nodes take the free slot among the nodes in hand, else join the queue, whose entries are taken first
// in, first out.
namespace LyN::MotionLibrary {

namespace {

constexpr f32 kScale = 0.003921569f;  // 0xDB5BB0: 0x3B808081, 1/255 for the quantised bytes

struct Slot {
    f32 size[3], origin[3];
    u32 node = 0;
};

struct Child {
    f32 lo[3], hi[3];
};

// The node's two children's boxes from its bytes and its own box (the origin and size it was
// reached with): the byte as a fraction of 255 times the size, the lower bound added to the origin and
// the upper bound taken from the origin + size; each axis' flag bit picks which child has it
void childBoxes(const MeshTreeNode& node, const Slot& s, Child& first, Child& second) {
    for (int k = 0; k < 3; k++) {
        const f32 max = s.size[k] + s.origin[k];
        const f32 lower = (f32(node.low[k]) * kScale) * s.size[k] + s.origin[k];
        const f32 upper = max - (f32(node.high[k]) * kScale) * s.size[k];
        const bool firstHigher = (node.flags & (4 << k)) != 0, firstLower = (node.flags & (0x20 << k)) != 0;

        first.lo[k] = firstHigher ? lower : s.origin[k];
        second.lo[k] = firstHigher ? s.origin[k] : lower;
        first.hi[k] = firstLower ? upper : max;
        second.hi[k] = firstLower ? max : upper;
    }
}

// The walk over the tree whose box is `size` from `origin`: `rejected` says whether a child's box is
// passed over (CMPLTPS tests: a NaN doesn't pass over)
template <class Rejected>
u32 walk(const std::vector<MeshTreeNode>& nodes, const f32 size[3], const f32 origin[3], u32 maxCount, u16* out,
         Rejected&& rejected) {
    if (nodes.empty()) return 0;
    auto slotOf = [](const Child& c, u16 node) {
        Slot s;
        for (int k = 0; k < 3; k++) s.size[k] = c.hi[k] - c.lo[k], s.origin[k] = c.lo[k];
        s.node = node;
        return s;
    };

    std::vector<Slot> queue;
    u32 fetched = 0;
    Slot held[2];
    int have = 1;  // EDI: the nodes in hand

    for (int k = 0; k < 3; k++) held[0].size[k] = size[k], held[0].origin[k] = origin[k];
    held[0].node = 0;
    u32 count = 0;

    for (;;) {
        if (have == 0) held[0] = queue[fetched++];
        if (have != 2 && fetched >= queue.size()) {
            // One node: both its children
            const MeshTreeNode& node = nodes[held[0].node];
            Child kids[2];
            childBoxes(node, held[0], kids[0], kids[1]);
            have = 0;
            const bool skip[2] = {rejected(kids[0]), rejected(kids[1])};
            for (int c = 0; c < 2; c++) {
                if (skip[c]) continue;
                if (node.flags & (1 << c)) {
                    out[count++] = node.child[c];
                    if (count >= maxCount) return count;
                } else if (have == 0) {
                    held[0] = slotOf(kids[c], node.child[c]);
                    have = 1;
                } else {
                    held[1] = slotOf(kids[c], node.child[c]);
                    have = 2;
                }
            }
        } else {
            // Two nodes: the four children, in the order first and second of the first node, then of the
            // second; the inner ones take the free slots, else join the queue
            if (have != 2) held[1] = queue[fetched++];
            const MeshTreeNode* pair[2] = {&nodes[held[0].node], &nodes[held[1].node]};
            Child kids[4];
            childBoxes(*pair[0], held[0], kids[0], kids[1]);
            childBoxes(*pair[1], held[1], kids[2], kids[3]);
            bool skip[4];
            for (int c = 0; c < 4; c++) skip[c] = rejected(kids[c]);
            have = 0;
            Slot next[2];
            for (int c = 0; c < 4; c++) {
                if (skip[c]) continue;
                const MeshTreeNode& node = *pair[c / 2];
                const int side = c & 1;
                if (node.flags & (1 << side)) {
                    out[count++] = node.child[side];
                    if (count >= maxCount) return count;
                } else {
                    const Slot s = slotOf(kids[c], node.child[side]);
                    if (have < 2)
                        next[have++] = s;
                    else
                        queue.push_back(s);
                }
            }

            held[0] = next[0];
            held[1] = next[1];
        }

        if (!(fetched < queue.size() || have != 0)) break;
    }

    return count;
}

// The box query's test (0x8844D0): the query lies wholly beyond the child's box on some axis
struct BoxTest {
    f32 lo[3], hi[3];
    bool operator()(const Child& c) const {
        for (int k = 0; k < 3; k++)
            if (c.hi[k] < lo[k] || hi[k] < c.lo[k]) return true;
        return false;
    }
};

// The segment query's test (0x886B00 for a child, 0x886C00 for four): the separating axes of a
// segment (its middle, its half displacement) and a box grown by the extents: the box's three axes, and
// the three of the cross products of the displacement with them, 1e-4 of the box's size added in
// to the box's reach on the cross axes
struct SegmentTest {
    f32 mid[3], half[3], extent[3];
    bool operator()(const Child& c) const {
        f32 centre[3], reach[3], m[3], h[3];
        for (int k = 0; k < 3; k++) {
            centre[k] = 0.5f * (c.hi[k] + c.lo[k]);
            const f32 box = c.hi[k] - centre[k];
            reach[k] = box + extent[k];
            m[k] = mid[k] - centre[k];
            h[k] = std::fabs(half[k]);
        }

        for (int k = 0; k < 3; k++)
            if ((h[k] + reach[k]) - std::fabs(m[k]) < 0.0f) return true;
        f32 tolerance[3];
        for (int k = 0; k < 3; k++) tolerance[k] = reach[k] * 0.0001f + h[k];

        // (m x half) against (T.yzx * R.zxy + T.zxy * R.yzx)
        const f32 cross[3] = {half[2] * m[1] - half[1] * m[2], half[0] * m[2] - half[2] * m[0],
                              half[1] * m[0] - half[0] * m[1]};
        for (int k = 0; k < 3; k++) {
            const int a = (k + 1) % 3, b = (k + 2) % 3;
            const f32 sum = tolerance[a] * reach[b] + tolerance[b] * reach[a];
            if (sum - std::fabs(cross[k]) < 0.0f) return true;
        }

        return false;
    }
};

}  // namespace

u32 MeshTree::query(const Aabb& box, u32 maxCount, u16* out) const {
    const f32 size[3] = {size_.x, size_.y, size_.z}, origin[3] = {origin_.x, origin_.y, origin_.z};
    return walk(nodes_, size, origin, maxCount, out,
                BoxTest{{box.min.x, box.min.y, box.min.z}, {box.max.x, box.max.y, box.max.z}});
}

u32 MeshTree::querySegment(Vec3 origin, Vec3 dir, f32 length, Vec3 extents, Vec3 scale, u32 maxCount, u16* out) const {
    // 0x886F60: the tree's box scaled by the mesh's scale
    const f32 size[3] = {scale.x * size_.x, size_.y * scale.y, size_.z * scale.z};
    const f32 start[3] = {scale.x * origin_.x, origin_.y * scale.y, origin_.z * scale.z};
    const f32 d[3] = {dir.x * length, dir.y * length, dir.z * length};

    // Along an axis (two of the direction's components at most 1e-4: 1e-4 − |c| is not below 0): the
    // box of the segment grown by the extents, through the box walk (0x8844D0)
    int flat = 0;
    const f32 comps[3] = {dir.x, dir.y, dir.z};
    for (f32 c : comps) flat += 0.0001f - std::fabs(c) < 0.0f || std::isnan(0.0001f - std::fabs(c)) ? 0 : 1;
    if (flat > 1) {
        const f32 o[3] = {origin.x, origin.y, origin.z}, e[3] = {extents.x, extents.y, extents.z};
        BoxTest test;
        for (int k = 0; k < 3; k++) {
            const f32 end = o[k] + d[k];
            const f32 lo = (end - o[k] < 0.0f || std::isnan(end - o[k])) ? end : o[k];
            const f32 hi = (end - o[k] < 0.0f || std::isnan(end - o[k])) ? o[k] : end;

            test.lo[k] = lo - e[k];
            test.hi[k] = e[k] + hi;
        }

        return walk(nodes_, size, start, maxCount, out, test);
    }

    // Else the segment's test: the middle and half of the displacement (the half the displacement
    // times 0.5)
    SegmentTest test;
    const f32 o[3] = {origin.x, origin.y, origin.z};
    for (int k = 0; k < 3; k++) {
        test.half[k] = d[k] * 0.5f;
        test.mid[k] = o[k] + test.half[k];
    }

    test.extent[0] = extents.x, test.extent[1] = extents.y, test.extent[2] = extents.z;
    return walk(nodes_, size, start, maxCount, out, test);
}

}  // namespace LyN::MotionLibrary
