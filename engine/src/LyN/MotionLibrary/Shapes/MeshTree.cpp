#include "MotionLibrary/Shapes/MeshTree.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <vector>

// MeshTree (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   mesh_tree.cpp                     (no class of its own)
//   mesh_tree_walk.cpp                (no class of its own)

namespace LyN::MotionLibrary {

// The build (0x884FB0) in the exe's own order of operations, every float expression as it computes
// it (built with -ffp-contract=off); the walk is MeshTree.cpp.
namespace {

constexpr f32 kEpsilon = 0.0019607844f;  // 0xCB3088: 1/510, the quantisation's pull-back
constexpr f32 kGrow = 1.000001f;          // 0xCB2670: 0x3F800008, the boxes' growth

// 0x902940: a triangle's record (0x2C bytes in the exe): its index, its centre and its box
struct TriBox {
    u16 index = 0;
    f32 centre[3] = {};
    f32 lo[3] = {}, hi[3] = {};
};

// A box as 0x902A90 makes it: min xyz then max xyz
struct Box6 {
    f32 lo[3], hi[3];
};

// CVTTSS2SI then the low byte (a value out of the integer range gives 0x80000000: byte 0)
u8 truncatedByte(f32 v) {
    const i32 i = v >= -2147483648.0f && v < 2147483648.0f ? i32(v) : i32(0x80000000u);
    return u8(i);
}

f32 minOf(f32 v, f32 cur) { return v - cur < 0.0f ? v : cur; }  // if (v - cur < 0) cur = v
f32 maxOf(f32 v, f32 cur) { return 0.0f <= v - cur ? v : cur; }  // if (0 <= v - cur) cur = v

// The three lanes of a triangle's points through MINPS / MAXPS (the w lane masked to 0): the
// second operand when the comparison fails
TriBox triangleBox(const std::vector<Vec3>& points, const std::array<u16, 3>& t, u16 index) {
    TriBox b;
    b.index = index;
    f32 lo[3] = {3.4028235e+38f, 3.4028235e+38f, 3.4028235e+38f};
    f32 hi[3] = {-3.4028235e+38f, -3.4028235e+38f, -3.4028235e+38f};
    for (u16 v : t) {
        const f32 p[3] = {points[v].x, points[v].y, points[v].z};
        for (int k = 0; k < 3; k++) {
            lo[k] = p[k] < lo[k] ? p[k] : lo[k];  // MINPS(p, acc)
            hi[k] = p[k] > hi[k] ? p[k] : hi[k];  // MAXPS(p, acc)
        }
    }

    for (int k = 0; k < 3; k++) b.lo[k] = lo[k], b.hi[k] = hi[k];
    b.centre[0] = (lo[0] + hi[0]) * 0.5f;
    b.centre[1] = (hi[1] + lo[1]) * 0.5f;
    b.centre[2] = (hi[2] + lo[2]) * 0.5f;

    return b;
}

// The key the radix passes (0x883310, 0x883240, 0x8833D0, 0x8834A0) and the short sort (0x8873B0)
// order a triangle by: the centre's bits as a signed integer, negated when it is negative, else
// 0x7FFFFFFF added
u32 sortKey(f32 v) {
    const i32 k = std::bit_cast<i32>(v);
    return k < 0 ? u32(0) - u32(k) : u32(k) + 0x7FFFFFFFu;
}

class Builder {
public:
    Builder(const std::vector<Vec3>& points, const std::vector<std::array<u16, 3>>& triangles) {
        const u32 n = u32(triangles.size());
        tri_.resize(n);
        for (u32 i = 0; i < n; i++) tri_[i] = triangleBox(points, triangles[i], u16(i));
        perm_.resize(n);
        for (u32 i = 0; i < n; i++) perm_[i] = u16(i);
        pre_.assign(n, 0.0f);
        suf_.assign(n, 0.0f);
    }

    u32 count() const { return u32(tri_.size()); }

    // 0x902A90: the box of the triangles perm[begin .. end)
    Box6 unionBox(u32 begin, u32 end) const {
        const TriBox& first = box(begin);
        Box6 r{{first.lo[0], first.lo[1], first.lo[2]}, {first.hi[0], first.hi[1], first.hi[2]}};
        for (u32 i = begin + 1; i < end; i++) {
            const TriBox& t = box(i);
            for (int k = 0; k < 3; k++) {
                r.lo[k] = minOf(t.lo[k], r.lo[k]);
                r.hi[k] = hi(t.hi[k], r.hi[k]);
            }
        }

        return r;
    }

    // The root's node and the nodes under it (0x884FB0), into `nodes`
    void build(const f32 size[3], const f32 origin[3], std::vector<MeshTreeNode>& nodes);

private:
    const TriBox& box(u32 i) const { return tri_[perm_[i]]; }  // 0x902BD0
    static f32 hi(f32 v, f32 cur) { return v - cur < 0.0f ? cur : v; }

    static f32 volume(const f32 lo[3], const f32 hi[3]) { return (hi[2] - lo[2]) * (hi[0] - lo[0]) * (hi[1] - lo[1]); }

    // The perm range sorted by a centre's key, in place, as the exe does: a stable bubble sort for
    // 0x12 triangles or fewer (0x8873B0, 0x887470, 0x887510) else four stable counting passes on the
    // key's bytes (0x883310, 0x883240, 0x8833D0, 0x8834A0 for x; the y and z twins), through a copy
    void sortAxis(u32 start, u32 end, int axis) {
        const u32 n = end - start;
        auto key = [&](u16 t) { return sortKey(tri_[t].centre[axis]); };
        if (n <= 0x12) {
            std::stable_sort(perm_.begin() + start, perm_.begin() + end, [&](u16 a, u16 b) { return key(a) < key(b); });
            return;
        }

        scratch_.resize(n);
        u16* from = perm_.data() + start;
        u16* to = scratch_.data();
        for (int pass = 0; pass < 4; pass++) {
            u32 counts[256] = {};
            const int shift = pass * 8;
            for (u32 i = 0; i < n; i++) counts[(key(from[i]) >> shift) & 0xFF]++;
            u32 sum = 0;
            for (u32& c : counts) {
                const u32 here = c;
                c = sum;
                sum += here;
            }

            for (u32 i = 0; i < n; i++) to[counts[(key(from[i]) >> shift) & 0xFF]++] = from[i];
            std::swap(from, to);
        }
    }

    struct Split {
        f32 cost;   // the larger of the two halves' volumes
        u32 index;  // where the second half starts
    };

    // The split along the order the range is in: the volumes of the boxes of every prefix and every
    // suffix, and from the middle outward the first candidate that is balanced (its volumes' sum within
    // a quarter more than their difference) and under 0.99 of the best so far, which starts at 0.95 of
    // the middle's
    Split sah(u32 start, u32 end);

    std::vector<TriBox> tri_;  // the exe's 0x2C-byte records, by triangle
    std::vector<u16> perm_;    // +0x10: the triangles in the order the build sorts them
    std::vector<f32> pre_, suf_;
    std::vector<u16> scratch_;  // the counting passes' copy
};

Builder::Split Builder::sah(u32 start, u32 end) {
    const u32 n = end - start;

    // The prefixes: pre[i] the volume of the box of perm[start .. i]
    {
        const TriBox& f = box(start);
        f32 lo[3] = {f.lo[0], f.lo[1], f.lo[2]}, hi[3] = {f.hi[0], f.hi[1], f.hi[2]};
        for (u32 i = start; i < end - 1; i++) {
            const TriBox& t = box(i);
            for (int k = 0; k < 3; k++) {
                lo[k] = minOf(t.lo[k], lo[k]);
                hi[k] = maxOf(t.hi[k], hi[k]);
            }

            pre_[i] = volume(lo, hi);
        }
    }

    // The suffixes: suf[i] the volume of the box of perm[i + 1 .. end)
    {
        const TriBox& l = box(end - 1);
        f32 lo[3] = {l.lo[0], l.lo[1], l.lo[2]}, hi[3] = {l.hi[0], l.hi[1], l.hi[2]};
        u32 j = end - 1;
        u32 at = end - 2;
        while (start < j) {
            const TriBox& t = box(j);
            for (int k = 0; k < 3; k++) {
                lo[k] = minOf(t.lo[k], lo[k]);
                hi[k] = maxOf(t.hi[k], hi[k]);
            }

            j--;
            suf_[at--] = volume(lo, hi);
        }
    }

    const u32 mid = (end - 2 + start) >> 1;
    f32 best = f32(mid) + 0.0f;
    f32 reference = (pre_[mid] + suf_[mid]) * 0.95f;
    f32 step = 1.0f;

    auto accept = [&](u32 i, f32 sum) {
        return 0.0f <= sum - std::fabs(pre_[i] - suf_[i]) * 1.25f && sum - reference * 0.99f < 0.0f;
    };

    if (mid != start) {
        for (u32 k = 1; k <= mid - start; k++) {
            const u32 below = mid - k;
            const f32 sumBelow = suf_[below] + pre_[below];
            if (accept(below, sumBelow)) {
                best = f32(mid) - step;
                reference = sumBelow;
            }

            const u32 above = mid + k;
            const f32 sumAbove = pre_[above] + suf_[above];
            if (accept(above, sumAbove)) {
                best = step + f32(mid);
                reference = sumAbove;
            }

            step = step + 1.0f;
        }
    }

    if (((n - 1) & 1) == 0) {  // an odd count leaves its last candidate, end - 2, out of the walk above
        const f32 sum = suf_[end - 2] + pre_[end - 2];
        if (0.0f <= sum - std::fabs(pre_[end - 2] - suf_[end - 2]) * 1.25f && sum - reference * 0.99f < 0.0f)
            best = step + f32(mid);
    }

    const u32 b = u32(best);  // FISTP truncating (the control word's rounding bits set to 11)
    f32 cost = suf_[b];
    if (suf_[b] - pre_[b] < 0.0f) cost = pre_[b];
    return {cost, b + 1};
}

// 0x902490 (with 0x902850 for each bound): the node's bytes from the two children's boxes and the
// parent's: per axis, the lower bound of the child that starts higher (flag 4, 8, 0x10 when it is the first) and the upper bound of
// the child that ends lower (0x20, 0x40, 0x80 when it is the first)
void writeNode(MeshTreeNode& node, const Box6& a, const Box6& b, const Box6& parent, u8 leafFlags, u16 left,
               u16 right) {
    u8 flags = 0;
    for (int k = 0; k < 3; k++) {
        const f32 pmin = parent.lo[k], pmax = parent.hi[k];

        // The lower bound (0x902850): the higher of the two minima, less 1/510, not below the parent's
        {
            const bool firstHigher = b.lo[k] < a.lo[k];
            const f32 v = (firstHigher ? a.lo[k] : b.lo[k]) - kEpsilon;
            f32 t = 0.0f <= pmin - v ? pmin : v;

            if (pmax - t < 0.0f) t = pmax;
            if (firstHigher) flags = u8(flags + (4 << k));
            node.low[k] = pmax - pmin == 0.0f ? 0 : truncatedByte(((t - pmin) * 255.0f) / (pmax - pmin));
        }

        // The upper bound: the lower of the two maxima, plus 1/510, not above the parent's, counted
        // from the parent's maximum
        {
            const bool firstLower = a.hi[k] < b.hi[k];
            const f32 v = (firstLower ? a.hi[k] : b.hi[k]) + kEpsilon;
            f32 t = pmin - v < 0.0f ? v : pmin;

            if (pmax - t < 0.0f) t = pmax;
            if (firstLower) flags = u8(flags + (0x20 << k));
            node.high[k] = pmax - pmin == 0.0f ? 0 : truncatedByte(((pmax - t) * 255.0f) / (pmax - pmin));
        }
    }

    node.flags = u8(flags | leafFlags);
    node.child[0] = left;
    node.child[1] = right;
}

f32 forward(u8 b) { return f32(b) / 255.0f; }          // DAT_00CB2C88 (b / 255)
f32 backward(u8 b) { return forward(u8(255 - b)); }    // DAT_00CB3084 read downward: (255 - b) / 255

struct Pending {
    u32 start, end;
    f32 size[3], origin[3];
    u32 node;
};

void Builder::build(const f32 sizeIn[3], const f32 originIn[3], std::vector<MeshTreeNode>& nodes) {
    const u32 n = count();
    u32 start = 0, end = n;
    f32 size[3] = {sizeIn[0], sizeIn[1], sizeIn[2]};
    f32 origin[3] = {originIn[0], originIn[1], originIn[2]};
    u32 slot = 0;      // local_8C: the current range's node
    u32 nextNode = 1;  // local_84
    std::vector<Pending> queue;
    i32 pos = -1;           // local_74
    bool loaded = false;    // bVar3: this iteration takes its range from the queue
    bool leftNext = true;   // bVar4
    std::vector<u16> saved;

    for (;;) {
        if (loaded) {
            const Pending& e = queue[size_t(pos)];
            start = e.start, end = e.end, slot = e.node;
            for (int k = 0; k < 3; k++) size[k] = e.size[k], origin[k] = e.origin[k];
        }

        // The node's box: the origin and size added (local_70, local_58, local_54 and the copies)
        Box6 parent;
        for (int k = 0; k < 3; k++) parent.lo[k] = origin[k], parent.hi[k] = origin[k] + size[k];
        loaded = true;

        // The three sorts' splits: the best axis' order, the sorted triangles saved in between
        sortAxis(start, end, 0);
        const Split x = sah(start, end);
        saved.assign(perm_.begin() + start, perm_.begin() + end);
        sortAxis(start, end, 1);
        const Split y = sah(start, end);
        if (y.cost < x.cost) saved.assign(perm_.begin() + start, perm_.begin() + end);
        sortAxis(start, end, 2);
        const Split z = sah(start, end);
        u32 split = z.index;
        if (y.cost <= x.cost || z.cost <= x.cost) {
            if (y.cost < z.cost) {
                std::copy(saved.begin(), saved.end(), perm_.begin() + start);
                split = y.index;
            }
        } else {
            std::copy(saved.begin(), saved.end(), perm_.begin() + start);
            split = x.index;
        }

        // The two halves' boxes, their counts, and the numbers of their children
        const Box6 a = unionBox(start, split), b = unionBox(split, end);
        const u32 leftCount = split - start, rightCount = end - split;
        u8 leafFlags = 0;
        u16 leftIndex, rightIndex;

        if (leftCount == 1) {
            leafFlags |= 1;
            leftIndex = tri_[perm_[start]].index;  // 0x902A70
        } else {
            leftIndex = u16(nextNode++);
        }

        if (rightCount == 1) {
            leafFlags |= 2;
            rightIndex = tri_[perm_[split]].index;
        } else {
            rightIndex = u16(nextNode++);
        }

        MeshTreeNode& node = nodes[slot];
        writeNode(node, a, b, parent, leafFlags, leftIndex, rightIndex);

        // The children's boxes as the node's bytes give them back (the exe goes on from these, not from
        // the exact boxes): per axis the first child's bounds, then the second's
        Box6 first, second;
        for (int k = 0; k < 3; k++) {
            const f32 lower = forward(node.low[k]) * size[k] + origin[k];
            const f32 upper = backward(node.high[k]) * size[k] + origin[k];
            const bool firstHigher = (node.flags & (4 << k)) != 0, firstLower = (node.flags & (0x20 << k)) != 0;

            first.lo[k] = firstHigher ? lower : parent.lo[k];
            second.lo[k] = firstHigher ? parent.lo[k] : lower;
            first.hi[k] = firstLower ? upper : parent.hi[k];
            second.hi[k] = firstLower ? parent.hi[k] : upper;
        }

        auto sizeOf = [&](const Box6& c, int k) { return (c.hi[k] - c.lo[k]) * kGrow; };

        // The left child, a node that needs its range worked: right now when nothing waits in the queue,
        // else after the ones already queued
        if (leftCount != 1) {
            if (i32(queue.size()) - 1 == pos) {
                pos = pos - 1;
                loaded = false;
                leftNext = true;
            } else {
                queue.push_back({start,
                                 split,
                                 {sizeOf(first, 0), sizeOf(first, 1), sizeOf(first, 2)},
                                 {first.lo[0], first.lo[1], first.lo[2]},
                                 leftIndex});
            }
        }

        // The right child likewise
        bool takeRight = false;
        if (rightCount == 1) {
            // a triangle: nothing to work
        } else if (i32(queue.size()) - 1 != pos) {
            queue.push_back({split,
                             end,
                             {sizeOf(second, 0), sizeOf(second, 1), sizeOf(second, 2)},
                             {second.lo[0], second.lo[1], second.lo[2]},
                             rightIndex});
        } else {
            pos = pos - 1;
            leftNext = false;
            loaded = false;
            takeRight = true;
        }

        if (takeRight || (!loaded && !leftNext)) {
            // Work the right child next
            for (int k = 0; k < 3; k++) size[k] = sizeOf(second, k), origin[k] = second.lo[k];
            start = split;
            slot = rightIndex;
        } else if (!loaded) {
            // Work the left child next
            end = split;
            for (int k = 0; k < 3; k++) size[k] = sizeOf(first, k), origin[k] = first.lo[k];
            slot = leftIndex;
        }

        pos = pos + 1;
        if (i32(queue.size()) <= pos) return;
    }
}

}  // namespace

MeshTree::MeshTree(const std::vector<Vec3>& points, const std::vector<std::array<u16, 3>>& triangles) {
    Builder builder(points, triangles);

    // 0x886A30: the triangles' boxes' box (0x902A90): its size grown by 1.000001 and its minimum
    const Box6 all = builder.unionBox(0, builder.count());
    f32 size[3], origin[3];
    for (int k = 0; k < 3; k++) {
        size[k] = (all.hi[k] - all.lo[k]) * kGrow;
        origin[k] = all.lo[k];
    }

    size_ = {size[0], size[1], size[2]};
    origin_ = {origin[0], origin[1], origin[2]};
    nodes_.assign(builder.count() > 1 ? builder.count() - 1 : 0, MeshTreeNode{});
    builder.build(size, origin, nodes_);
}

// The tree's two walks (docs/formats/motion_library.md 8.1.1): the box walk (0x886F40 -> 0x8844D0) and
// the segment walk (0x886F60 -> 0x883BA0, or 0x8844D0 for a segment along an axis), which differ in
// the test a child's box is passed over by and in the bounds they start from; the traversal is the same.
// It works two nodes at a time (the packed code tests their four children at once): the nodes in hand
// (at most two) and the ones queued; the children that meet the query and are triangles are written
// in the order first child, second child of the first node, then the second node's; the ones that are
// nodes take the free slot among the nodes in hand, else join the queue, whose entries are taken first
// in, first out.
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
