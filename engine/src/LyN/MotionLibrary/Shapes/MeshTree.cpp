#include "MotionLibrary/Shapes/MeshTree.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <vector>

// MeshTree (source): the mesh shape's quantised AABB tree. Two halves, in this order:
//   - the build (class Builder, 0x884FB0): sorts the kept triangles along each axis, picks the split with the
//     smaller larger-child volume and writes the tree's 12-byte nodes (the MeshTree constructor drives it);
//   - the walks (MeshTree::query, MeshTree::querySegment): one traversal, two tests for a child's box
//     (the box test 0x8844D0, the segment test 0x883BA0), docs/formats/motion_library.md 8.1.1.
// Was: mesh_tree.cpp, mesh_tree_walk.cpp (neither had a class of its own).
// Specified in docs/formats/motion_library.md 8.1.1.

namespace LyN::MotionLibrary {

// The build (0x884FB0) in the exe's own order of operations, every float expression as it computes
// it (built with -ffp-contract=off); the walk is MeshTree.cpp.
namespace {

constexpr f32 kQuantisationPullBack = 0.0019607844f;  // 0xCB3088: 1/510, the quantisation's pull-back
constexpr f32 kBoxGrowth = 1.000001f;                 // 0xCB2670: 0x3F800008, the boxes' growth

// The byte's range: a quantised bound is a byte over 255 of the parent's size (0xCB2C88, 0xCB3084)
constexpr f32 kByteSteps = 255.0f;
constexpr i32 kByteMax = 255;

// The first child's flags in a node's byte 3 (see MeshTree.h): per axis (shifted by 0, 1, 2 for x, y, z) the child
// that starts higher and the child that ends lower; the leaf flags say a child is a triangle
constexpr i32 kFirstChildIsTriangle = 1;
constexpr i32 kSecondChildIsTriangle = 2;
constexpr i32 kFirstStartsHigher = 4;  // bits 2, 3, 4
constexpr i32 kFirstEndsLower = 0x20;  // bits 5, 6, 7

// The start of a box's minimum / maximum search (FLT_MAX)
constexpr f32 kFloatMax = 3.4028235e+38f;

// CVTTSS2SI's range: a value out of it gives the integer indefinite (0x80000000), whose low byte is 0
constexpr f32 kIntegerRangeLow = -2147483648.0f;
constexpr f32 kIntegerRangeHigh = 2147483648.0f;
constexpr u32 kIntegerIndefinite = 0x80000000u;

// The radix passes' key (0x883310, 0x883240, 0x8833D0, 0x8834A0): the centre's bits as a signed integer, negated when
// it is negative, else this added
constexpr u32 kSortKeyBias = 0x7FFFFFFFu;

// Up to this many triangles the exe sorts with the short stable sort (0x8873B0, 0x887470, 0x887510), else with four
// stable counting passes (one per byte of the key) of 256 buckets
constexpr u32 kShortSortMaxCount = 0x12;
constexpr int kRadixPasses = 4;
constexpr u32 kRadixBuckets = 256;
constexpr u32 kRadixMask = 0xFF;
constexpr int kRadixBitsPerPass = 8;

// The split search's factors (see Builder::sah): the best so far starts at kSplitStartFraction of the middle's
// volumes' sum, a candidate wins when under kSplitImprovement of the best so far and when its two volumes' sum is
// within kSplitBalance of their difference
constexpr f32 kSplitStartFraction = 0.95f;
constexpr f32 kSplitImprovement = 0.99f;
constexpr f32 kSplitBalance = 1.25f;

// 0x902940: a triangle's record (0x2C bytes in the exe): its index, its centre and its box
struct TriBox {
    u16 index = 0;
    f32 centre[3] = {};
    f32 minimum[3] = {};
    f32 maximum[3] = {};
};

// A box as 0x902A90 makes it: min xyz then max xyz
struct Box6 {
    f32 minimum[3];
    f32 maximum[3];
};

// CVTTSS2SI then the low byte (a value out of the integer range gives 0x80000000: byte 0)
u8 truncatedByte(f32 value) {
    const i32 truncated = value >= kIntegerRangeLow && value < kIntegerRangeHigh ? i32(value) : i32(kIntegerIndefinite);
    return u8(truncated);
}

f32 minOf(f32 value, f32 current) { return value - current < 0.0f ? value : current; }  // if (v - cur < 0) cur = v
f32 maxOf(f32 value, f32 current) { return 0.0f <= value - current ? value : current; }  // if (0 <= v - cur) cur = v

// The three lanes of a triangle's points through MINPS / MAXPS (the w lane masked to 0): the
// second operand when the comparison fails
TriBox triangleBox(const std::vector<Vec3>& points, const std::array<u16, 3>& corners, u16 index) {
    TriBox result;
    result.index = index;
    f32 minimum[3] = {kFloatMax, kFloatMax, kFloatMax};
    f32 maximum[3] = {-kFloatMax, -kFloatMax, -kFloatMax};
    for (u16 corner : corners) {
        const f32 point[3] = {points[corner].x, points[corner].y, points[corner].z};
        for (int k = 0; k < 3; k++) {
            minimum[k] = point[k] < minimum[k] ? point[k] : minimum[k];  // MINPS(p, acc)
            maximum[k] = point[k] > maximum[k] ? point[k] : maximum[k];  // MAXPS(p, acc)
        }
    }

    for (int k = 0; k < 3; k++) {
        result.minimum[k] = minimum[k];
        result.maximum[k] = maximum[k];
    }

    result.centre[0] = (minimum[0] + maximum[0]) * 0.5f;
    result.centre[1] = (maximum[1] + minimum[1]) * 0.5f;
    result.centre[2] = (maximum[2] + minimum[2]) * 0.5f;

    return result;
}

// The key the radix passes (0x883310, 0x883240, 0x8833D0, 0x8834A0) and the short sort (0x8873B0)
// order a triangle by: the centre's bits as a signed integer, negated when it is negative, else
// 0x7FFFFFFF added
u32 sortKey(f32 value) {
    const i32 bits = std::bit_cast<i32>(value);
    return bits < 0 ? u32(0) - u32(bits) : u32(bits) + kSortKeyBias;
}

// The build of the tree's nodes (0x884FB0): the triangles' boxes, their sort along each axis, the split search and
// the node bytes. A node's range is worked in the exe's own order (a queue of the ranges that wait).
class Builder {
public:
    Builder(const std::vector<Vec3>& points, const std::vector<std::array<u16, 3>>& triangles) {
        const u32 count = u32(triangles.size());
        triangleBoxes_.resize(count);
        for (u32 i = 0; i < count; i++) triangleBoxes_[i] = triangleBox(points, triangles[i], u16(i));
        permutation_.resize(count);
        for (u32 i = 0; i < count; i++) permutation_[i] = u16(i);
        prefixVolumes_.assign(count, 0.0f);
        suffixVolumes_.assign(count, 0.0f);
    }

    u32 count() const { return u32(triangleBoxes_.size()); }

    // 0x902A90: the box of the triangles perm[begin .. end)
    Box6 unionBox(u32 begin, u32 end) const {
        const TriBox& first = box(begin);
        Box6 result{{first.minimum[0], first.minimum[1], first.minimum[2]},
                    {first.maximum[0], first.maximum[1], first.maximum[2]}};

        for (u32 i = begin + 1; i < end; i++) {
            const TriBox& triangle = box(i);
            for (int k = 0; k < 3; k++) {
                result.minimum[k] = minOf(triangle.minimum[k], result.minimum[k]);
                result.maximum[k] = maxNaNToNew(triangle.maximum[k], result.maximum[k]);
            }
        }

        return result;
    }

    // The root's node and the nodes under it (0x884FB0), into `nodes`
    void build(const f32 size[3], const f32 origin[3], std::vector<MeshTreeNode>& nodes);

private:
    const TriBox& box(u32 i) const { return triangleBoxes_[permutation_[i]]; }  // 0x902BD0

    // The maximum as maxOf computes it, but a difference that is NaN gives the new value (maxOf gives the current)
    static f32 maxNaNToNew(f32 value, f32 current) { return value - current < 0.0f ? current : value; }

    static f32 volume(const f32 minimum[3], const f32 maximum[3]) {
        return (maximum[2] - minimum[2]) * (maximum[0] - minimum[0]) * (maximum[1] - minimum[1]);
    }

    // The perm range sorted by a centre's key, in place, as the exe does: a stable bubble sort for
    // 0x12 triangles or fewer (0x8873B0, 0x887470, 0x887510) else four stable counting passes on the
    // key's bytes (0x883310, 0x883240, 0x8833D0, 0x8834A0 for x; the y and z twins), through a copy
    void sortAxis(u32 start, u32 end, int axis) {
        const u32 count = end - start;
        auto key = [&](u16 triangle) { return sortKey(triangleBoxes_[triangle].centre[axis]); };
        if (count <= kShortSortMaxCount) {
            std::stable_sort(permutation_.begin() + start, permutation_.begin() + end,
                             [&](u16 first, u16 second) { return key(first) < key(second); });
            return;
        }

        scratch_.resize(count);
        u16* from = permutation_.data() + start;
        u16* to = scratch_.data();
        for (int pass = 0; pass < kRadixPasses; pass++) {
            u32 counts[kRadixBuckets] = {};
            const int shift = pass * kRadixBitsPerPass;
            for (u32 i = 0; i < count; i++) counts[(key(from[i]) >> shift) & kRadixMask]++;
            u32 running = 0;
            for (u32& bucket : counts) {
                const u32 here = bucket;
                bucket = running;
                running += here;
            }

            for (u32 i = 0; i < count; i++) to[counts[(key(from[i]) >> shift) & kRadixMask]++] = from[i];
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

    std::vector<TriBox> triangleBoxes_;  // the exe's 0x2C-byte records, by triangle
    std::vector<u16> permutation_;       // +0x10: the triangles in the order the build sorts them
    std::vector<f32> prefixVolumes_, suffixVolumes_;
    std::vector<u16> scratch_;  // the counting passes' copy
};

Builder::Split Builder::sah(u32 start, u32 end) {
    const u32 count = end - start;

    // The prefixes: pre[i] the volume of the box of perm[start .. i]
    {
        const TriBox& firstBox = box(start);
        f32 minimum[3] = {firstBox.minimum[0], firstBox.minimum[1], firstBox.minimum[2]};
        f32 maximum[3] = {firstBox.maximum[0], firstBox.maximum[1], firstBox.maximum[2]};

        for (u32 i = start; i < end - 1; i++) {
            const TriBox& triangle = box(i);
            for (int k = 0; k < 3; k++) {
                minimum[k] = minOf(triangle.minimum[k], minimum[k]);
                maximum[k] = maxOf(triangle.maximum[k], maximum[k]);
            }

            prefixVolumes_[i] = volume(minimum, maximum);
        }
    }

    // The suffixes: suf[i] the volume of the box of perm[i + 1 .. end)
    {
        const TriBox& lastBox = box(end - 1);
        f32 minimum[3] = {lastBox.minimum[0], lastBox.minimum[1], lastBox.minimum[2]};
        f32 maximum[3] = {lastBox.maximum[0], lastBox.maximum[1], lastBox.maximum[2]};
        u32 j = end - 1;
        u32 slot = end - 2;
        while (start < j) {
            const TriBox& triangle = box(j);
            for (int k = 0; k < 3; k++) {
                minimum[k] = minOf(triangle.minimum[k], minimum[k]);
                maximum[k] = maxOf(triangle.maximum[k], maximum[k]);
            }

            j--;
            suffixVolumes_[slot--] = volume(minimum, maximum);
        }
    }

    const u32 middle = (end - 2 + start) >> 1;
    f32 best = f32(middle) + 0.0f;
    f32 reference = (prefixVolumes_[middle] + suffixVolumes_[middle]) * kSplitStartFraction;
    f32 step = 1.0f;

    auto accept = [&](u32 i, f32 sum) {
        return 0.0f <= sum - std::fabs(prefixVolumes_[i] - suffixVolumes_[i]) * kSplitBalance &&
               sum - reference * kSplitImprovement < 0.0f;
    };

    if (middle != start) {
        for (u32 k = 1; k <= middle - start; k++) {
            const u32 below = middle - k;
            const f32 sumBelow = suffixVolumes_[below] + prefixVolumes_[below];
            if (accept(below, sumBelow)) {
                best = f32(middle) - step;
                reference = sumBelow;
            }

            const u32 above = middle + k;
            const f32 sumAbove = prefixVolumes_[above] + suffixVolumes_[above];
            if (accept(above, sumAbove)) {
                best = step + f32(middle);
                reference = sumAbove;
            }

            step = step + 1.0f;
        }
    }

    if (((count - 1) & 1) == 0) {  // an odd count leaves its last candidate, end - 2, out of the walk above
        const f32 sum = suffixVolumes_[end - 2] + prefixVolumes_[end - 2];

        // the test of `accept` written out: calling the lambda here compiles to other instructions
        if (0.0f <= sum - std::fabs(prefixVolumes_[end - 2] - suffixVolumes_[end - 2]) * kSplitBalance &&
            sum - reference * kSplitImprovement < 0.0f)
            best = step + f32(middle);
    }

    const u32 bestIndex = u32(best);  // FISTP truncating (the control word's rounding bits set to 11)
    f32 cost = suffixVolumes_[bestIndex];
    if (suffixVolumes_[bestIndex] - prefixVolumes_[bestIndex] < 0.0f) cost = prefixVolumes_[bestIndex];
    return {cost, bestIndex + 1};
}

// 0x902490 (with 0x902850 for each bound): the node's bytes from the two children's boxes and the
// parent's: per axis, the lower bound of the child that starts higher (flag 4, 8, 0x10 when it is the first) and the
// upper bound of the child that ends lower (0x20, 0x40, 0x80 when it is the first)
void writeNode(MeshTreeNode& node, const Box6& firstBox, const Box6& secondBox, const Box6& parent, u8 leafFlags,
               u16 firstChild, u16 secondChild) {
    u8 flags = 0;
    for (int k = 0; k < 3; k++) {
        const f32 parentMin = parent.minimum[k];
        const f32 parentMax = parent.maximum[k];

        // The lower bound (0x902850): the higher of the two minima, less 1/510, not below the parent's
        {
            const bool firstHigher = secondBox.minimum[k] < firstBox.minimum[k];
            const f32 bound = (firstHigher ? firstBox.minimum[k] : secondBox.minimum[k]) - kQuantisationPullBack;
            f32 t = 0.0f <= parentMin - bound ? parentMin : bound;

            if (parentMax - t < 0.0f) t = parentMax;
            if (firstHigher) flags = u8(flags + (kFirstStartsHigher << k));
            node.low[k] = parentMax - parentMin == 0.0f
                              ? 0
                              : truncatedByte(((t - parentMin) * kByteSteps) / (parentMax - parentMin));
        }

        // The upper bound: the lower of the two maxima, plus 1/510, not above the parent's, counted
        // from the parent's maximum
        {
            const bool firstLower = firstBox.maximum[k] < secondBox.maximum[k];
            const f32 bound = (firstLower ? firstBox.maximum[k] : secondBox.maximum[k]) + kQuantisationPullBack;
            f32 t = parentMin - bound < 0.0f ? bound : parentMin;

            if (parentMax - t < 0.0f) t = parentMax;
            if (firstLower) flags = u8(flags + (kFirstEndsLower << k));
            node.high[k] = parentMax - parentMin == 0.0f
                               ? 0
                               : truncatedByte(((parentMax - t) * kByteSteps) / (parentMax - parentMin));
        }
    }

    node.flags = u8(flags | leafFlags);
    node.child[0] = firstChild;
    node.child[1] = secondChild;
}

f32 forward(u8 byte) { return f32(byte) / kByteSteps; }                // DAT_00CB2C88 (b / 255)
f32 backward(u8 byte) { return forward(u8(kByteMax - byte)); }  // DAT_00CB3084 read downward: (255 - b) / 255

// A range of triangles that waits to be worked (the build's queue): its box as the node's bytes give it back
struct Pending {
    u32 start, end;
    f32 size[3], origin[3];
    u32 node;
};

// The whole build as one routine, as 0x884FB0 is: it stays whole (a cut changes what the compiler inlines of the
// helpers above). Per range: the three sorts and their splits, the node's bytes, then the children; the next range
// to work is the child just made or the next one of the queue (the `local_` and `bVar` comments name the exe's
// variables).
void Builder::build(const f32 sizeIn[3], const f32 originIn[3], std::vector<MeshTreeNode>& nodes) {
    const u32 triangleCount = count();
    u32 start = 0, end = triangleCount;
    f32 size[3] = {sizeIn[0], sizeIn[1], sizeIn[2]};
    f32 origin[3] = {originIn[0], originIn[1], originIn[2]};
    u32 slot = 0;      // local_8C: the current range's node
    u32 nextNode = 1;  // local_84
    std::vector<Pending> queue;
    i32 queuePosition = -1;  // local_74
    bool loaded = false;     // bVar3: this iteration takes its range from the queue
    bool leftNext = true;    // bVar4
    std::vector<u16> saved;

    for (;;) {
        if (loaded) {
            const Pending& entry = queue[size_t(queuePosition)];
            start = entry.start;
            end = entry.end;
            slot = entry.node;
            for (int k = 0; k < 3; k++) {
                size[k] = entry.size[k];
                origin[k] = entry.origin[k];
            }
        }

        // The node's box: the origin and size added (local_70, local_58, local_54 and the copies)
        Box6 parent;
        for (int k = 0; k < 3; k++) {
            parent.minimum[k] = origin[k];
            parent.maximum[k] = origin[k] + size[k];
        }

        loaded = true;

        // The three sorts' splits: the best axis' order, the sorted triangles saved in between
        sortAxis(start, end, 0);
        const Split splitX = sah(start, end);
        saved.assign(permutation_.begin() + start, permutation_.begin() + end);
        sortAxis(start, end, 1);
        const Split splitY = sah(start, end);
        if (splitY.cost < splitX.cost) saved.assign(permutation_.begin() + start, permutation_.begin() + end);
        sortAxis(start, end, 2);
        const Split splitZ = sah(start, end);
        u32 split = splitZ.index;
        if (splitY.cost <= splitX.cost || splitZ.cost <= splitX.cost) {
            if (splitY.cost < splitZ.cost) {
                std::copy(saved.begin(), saved.end(), permutation_.begin() + start);
                split = splitY.index;
            }
        } else {
            std::copy(saved.begin(), saved.end(), permutation_.begin() + start);
            split = splitX.index;
        }

        // The two halves' boxes, their counts, and the numbers of their children
        const Box6 firstHalf = unionBox(start, split);
        const Box6 secondHalf = unionBox(split, end);
        const u32 leftCount = split - start;
        const u32 rightCount = end - split;
        u8 leafFlags = 0;
        u16 leftIndex, rightIndex;

        if (leftCount == 1) {
            leafFlags |= kFirstChildIsTriangle;
            leftIndex = triangleBoxes_[permutation_[start]].index;  // 0x902A70
        } else {
            leftIndex = u16(nextNode++);
        }

        if (rightCount == 1) {
            leafFlags |= kSecondChildIsTriangle;
            rightIndex = triangleBoxes_[permutation_[split]].index;
        } else {
            rightIndex = u16(nextNode++);
        }

        MeshTreeNode& node = nodes[slot];
        writeNode(node, firstHalf, secondHalf, parent, leafFlags, leftIndex, rightIndex);

        // The children's boxes as the node's bytes give them back (the exe goes on from these, not from
        // the exact boxes): per axis the first child's bounds, then the second's
        Box6 first, second;
        for (int k = 0; k < 3; k++) {
            const f32 lower = forward(node.low[k]) * size[k] + origin[k];
            const f32 upper = backward(node.high[k]) * size[k] + origin[k];
            const bool firstHigher = (node.flags & (kFirstStartsHigher << k)) != 0;
            const bool firstLower = (node.flags & (kFirstEndsLower << k)) != 0;

            first.minimum[k] = firstHigher ? lower : parent.minimum[k];
            second.minimum[k] = firstHigher ? parent.minimum[k] : lower;
            first.maximum[k] = firstLower ? upper : parent.maximum[k];
            second.maximum[k] = firstLower ? parent.maximum[k] : upper;
        }

        auto sizeOf = [&](const Box6& childBox, int k) {
            return (childBox.maximum[k] - childBox.minimum[k]) * kBoxGrowth;
        };

        // The left child, a node that needs its range worked: right now when nothing waits in the queue,
        // else after the ones already queued
        if (leftCount != 1) {
            if (i32(queue.size()) - 1 == queuePosition) {
                queuePosition = queuePosition - 1;
                loaded = false;
                leftNext = true;
            } else {
                queue.push_back({start,
                                 split,
                                 {sizeOf(first, 0), sizeOf(first, 1), sizeOf(first, 2)},
                                 {first.minimum[0], first.minimum[1], first.minimum[2]},
                                 leftIndex});
            }
        }

        // The right child likewise
        bool takeRight = false;
        if (rightCount == 1) {
            // a triangle: nothing to work
        } else if (i32(queue.size()) - 1 != queuePosition) {
            queue.push_back({split,
                             end,
                             {sizeOf(second, 0), sizeOf(second, 1), sizeOf(second, 2)},
                             {second.minimum[0], second.minimum[1], second.minimum[2]},
                             rightIndex});
        } else {
            queuePosition = queuePosition - 1;
            leftNext = false;
            loaded = false;
            takeRight = true;
        }

        if (takeRight || (!loaded && !leftNext)) {
            // Work the right child next
            for (int k = 0; k < 3; k++) {
                size[k] = sizeOf(second, k);
                origin[k] = second.minimum[k];
            }

            start = split;
            slot = rightIndex;
        } else if (!loaded) {
            // Work the left child next
            end = split;
            for (int k = 0; k < 3; k++) {
                size[k] = sizeOf(first, k);
                origin[k] = first.minimum[k];
            }

            slot = leftIndex;
        }

        queuePosition = queuePosition + 1;
        if (i32(queue.size()) <= queuePosition) return;
    }
}

}  // namespace

MeshTree::MeshTree(const std::vector<Vec3>& points, const std::vector<std::array<u16, 3>>& triangles) {
    Builder builder(points, triangles);

    // 0x886A30: the triangles' boxes' box (0x902A90): its size grown by 1.000001 and its minimum
    const Box6 all = builder.unionBox(0, builder.count());
    f32 size[3], origin[3];
    for (int k = 0; k < 3; k++) {
        size[k] = (all.maximum[k] - all.minimum[k]) * kBoxGrowth;
        origin[k] = all.minimum[k];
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

constexpr f32 kByteFraction = 0.003921569f;  // 0xDB5BB0: 0x3B808081, 1/255 for the quantised bytes

// The segment walk's two 1e-4 (the same number, two uses): a direction is "along an axis" when two of its components
// are at most this (MeshTree::querySegment), and the segment test adds this part of the box's reach to the cross
// axes' tolerance (SegmentTest)
constexpr f32 kAlongAxisComponentLimit = 0.0001f;
constexpr f32 kCrossReachScale = 0.0001f;

// A node waiting in the walk: the box it was reached with
struct Slot {
    f32 size[3], origin[3];
    u32 node = 0;
};

// A child's box
struct Child {
    f32 minimum[3], maximum[3];
};

// The node's two children's boxes from its bytes and its own box (the origin and size it was
// reached with): the byte as a fraction of 255 times the size, the lower bound added to the origin and
// the upper bound taken from the origin + size; each axis' flag bit picks which child has it
void childBoxes(const MeshTreeNode& node, const Slot& slot, Child& first, Child& second) {
    for (int k = 0; k < 3; k++) {
        const f32 maximum = slot.size[k] + slot.origin[k];
        const f32 lower = (f32(node.low[k]) * kByteFraction) * slot.size[k] + slot.origin[k];
        const f32 upper = maximum - (f32(node.high[k]) * kByteFraction) * slot.size[k];
        const bool firstHigher = (node.flags & (kFirstStartsHigher << k)) != 0;
        const bool firstLower = (node.flags & (kFirstEndsLower << k)) != 0;

        first.minimum[k] = firstHigher ? lower : slot.origin[k];
        second.minimum[k] = firstHigher ? slot.origin[k] : lower;
        first.maximum[k] = firstLower ? upper : maximum;
        second.maximum[k] = firstLower ? maximum : upper;
    }
}

// The walk over the tree whose box is `size` from `origin`: `rejected` says whether a child's box is
// passed over (CMPLTPS tests: a NaN doesn't pass over). It stays whole: the one-node and the two-node cases of a turn
// of its loop share the held nodes and the queue.
template <class Rejected>
u32 walk(const std::vector<MeshTreeNode>& nodes, const f32 size[3], const f32 origin[3], u32 maxCount,
         u16* outTriangles, Rejected&& rejected) {
    if (nodes.empty()) return 0;
    auto slotOf = [](const Child& childBox, u16 nodeIndex) {
        Slot slot;
        for (int k = 0; k < 3; k++) {
            slot.size[k] = childBox.maximum[k] - childBox.minimum[k];
            slot.origin[k] = childBox.minimum[k];
        }

        slot.node = nodeIndex;
        return slot;
    };

    std::vector<Slot> queue;
    u32 fetched = 0;
    Slot held[2];
    int have = 1;  // EDI: the nodes in hand

    for (int k = 0; k < 3; k++) {
        held[0].size[k] = size[k];
        held[0].origin[k] = origin[k];
    }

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
            for (int i = 0; i < 2; i++) {
                if (skip[i]) continue;
                if (node.flags & (kFirstChildIsTriangle << i)) {
                    outTriangles[count++] = node.child[i];
                    if (count >= maxCount) return count;
                } else if (have == 0) {
                    held[0] = slotOf(kids[i], node.child[i]);
                    have = 1;
                } else {
                    held[1] = slotOf(kids[i], node.child[i]);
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
            for (int i = 0; i < 4; i++) skip[i] = rejected(kids[i]);
            have = 0;
            Slot next[2];
            for (int i = 0; i < 4; i++) {
                if (skip[i]) continue;
                const MeshTreeNode& node = *pair[i / 2];
                const int side = i & 1;
                if (node.flags & (kFirstChildIsTriangle << side)) {
                    outTriangles[count++] = node.child[side];
                    if (count >= maxCount) return count;
                } else {
                    const Slot found = slotOf(kids[i], node.child[side]);
                    if (have < 2)
                        next[have++] = found;
                    else
                        queue.push_back(found);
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
    f32 minimum[3], maximum[3];
    bool operator()(const Child& child) const {
        for (int k = 0; k < 3; k++)
            if (child.maximum[k] < minimum[k] || maximum[k] < child.minimum[k]) return true;
        return false;
    }
};

// The segment query's test (0x886B00 for a child, 0x886C00 for four): the separating axes of a
// segment (its middle, its half displacement) and a box grown by the extents: the box's three axes, and
// the three of the cross products of the displacement with them, 1e-4 of the box's size added in
// to the box's reach on the cross axes
struct SegmentTest {
    f32 mid[3], half[3], extent[3];
    bool operator()(const Child& child) const {
        f32 centre[3], reach[3], offset[3], halfLength[3];
        for (int k = 0; k < 3; k++) {
            centre[k] = 0.5f * (child.maximum[k] + child.minimum[k]);
            const f32 box = child.maximum[k] - centre[k];
            reach[k] = box + extent[k];
            offset[k] = mid[k] - centre[k];
            halfLength[k] = std::fabs(half[k]);
        }

        for (int k = 0; k < 3; k++)
            if ((halfLength[k] + reach[k]) - std::fabs(offset[k]) < 0.0f) return true;
        f32 tolerance[3];
        for (int k = 0; k < 3; k++) tolerance[k] = reach[k] * kCrossReachScale + halfLength[k];

        // (m x half) against (T.yzx * R.zxy + T.zxy * R.yzx)
        const f32 cross[3] = {half[2] * offset[1] - half[1] * offset[2], half[0] * offset[2] - half[2] * offset[0],
                              half[1] * offset[0] - half[0] * offset[1]};
        for (int k = 0; k < 3; k++) {
            const int next = (k + 1) % 3;
            const int previous = (k + 2) % 3;
            const f32 sum = tolerance[next] * reach[previous] + tolerance[previous] * reach[next];

            if (sum - std::fabs(cross[k]) < 0.0f) return true;
        }

        return false;
    }
};

}  // namespace

u32 MeshTree::query(const Aabb& box, u32 maxCount, u16* outTriangles) const {
    const f32 size[3] = {size_.x, size_.y, size_.z};
    const f32 origin[3] = {origin_.x, origin_.y, origin_.z};
    return walk(nodes_, size, origin, maxCount, outTriangles,
                BoxTest{{box.min.x, box.min.y, box.min.z}, {box.max.x, box.max.y, box.max.z}});
}

u32 MeshTree::querySegment(Vec3 origin, Vec3 direction, f32 length, Vec3 extents, Vec3 scale, u32 maxCount,
                           u16* outTriangles) const {
    // 0x886F60: the tree's box scaled by the mesh's scale
    const f32 size[3] = {scale.x * size_.x, size_.y * scale.y, size_.z * scale.z};
    const f32 start[3] = {scale.x * origin_.x, origin_.y * scale.y, origin_.z * scale.z};
    const f32 displacement[3] = {direction.x * length, direction.y * length, direction.z * length};

    // Along an axis (two of the direction's components at most 1e-4: 1e-4 − |c| is not below 0): the
    // box of the segment grown by the extents, through the box walk (0x8844D0)
    int flat = 0;
    const f32 components[3] = {direction.x, direction.y, direction.z};
    for (f32 component : components) {
        flat += kAlongAxisComponentLimit - std::fabs(component) < 0.0f ||
                        std::isnan(kAlongAxisComponentLimit - std::fabs(component))
                    ? 0
                    : 1;
    }

    if (flat > 1) {
        const f32 segmentStart[3] = {origin.x, origin.y, origin.z};
        const f32 extentArray[3] = {extents.x, extents.y, extents.z};
        BoxTest test;

        for (int k = 0; k < 3; k++) {
            const f32 end = segmentStart[k] + displacement[k];
            const f32 minimum =
                (end - segmentStart[k] < 0.0f || std::isnan(end - segmentStart[k])) ? end : segmentStart[k];
            const f32 maximum =
                (end - segmentStart[k] < 0.0f || std::isnan(end - segmentStart[k])) ? segmentStart[k] : end;

            test.minimum[k] = minimum - extentArray[k];
            test.maximum[k] = extentArray[k] + maximum;
        }

        return walk(nodes_, size, start, maxCount, outTriangles, test);
    }

    // Else the segment's test: the middle and half of the displacement (the half the displacement
    // times 0.5)
    SegmentTest test;
    const f32 segmentStart[3] = {origin.x, origin.y, origin.z};
    for (int k = 0; k < 3; k++) {
        test.half[k] = displacement[k] * 0.5f;
        test.mid[k] = segmentStart[k] + test.half[k];
    }

    test.extent[0] = extents.x;
    test.extent[1] = extents.y;
    test.extent[2] = extents.z;
    return walk(nodes_, size, start, maxCount, outTriangles, test);
}

}  // namespace LyN::MotionLibrary
