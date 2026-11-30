#include <cmath>

#include "MotionLibrary/Body.h"
#include "MotionLibrary/Collision/KdTree.h"

// The k-d tree's segment walk (header: KdTree.h): 0x913A60 takes the proxies a box of half extents (the swept shape's)
// moved along a segment meets. A segment along an axis (two direction components of at most 1e-4) is walked as its
// box (0x9132D0); any other as the walk of KdTreeWalk.cpp with a separating-axis test of the segment against each
// box (the segment's centre and half vector, the box clipped to the segment's own box widened by 1e-4, the three
// axes of the box and the three of the segment crossed with them, in the exe's SSE operations: the inlined test
// of 0x913F2C, 0x914185, and the same in 0x9109F0).

namespace LyN::MotionLibrary {

namespace {

constexpr f32 kTiny = 0.0001f;               // 0xD251D0, 0xD25064
constexpr f32 kNoExtent = 1.0000000116860974e-07f;  // 0xC6CE0C: a half extent of at most this is none
constexpr f32 kHalf = 0.5f;

// minps / maxps: the second operand when either is not a number
f32 minOf(f32 a, f32 b) { return a < b ? a : b; }
f32 maxOf(f32 a, f32 b) { return a > b ? a : b; }

class SegmentProbe : public KdProbe {
public:
    SegmentProbe(Vec3 origin, Vec3 direction, f32 length, Vec3 extents, bool widened)
        : extents_(extents), widened_(widened) {
        // The half vector ((direction * length + origin) - origin) * 0.5, the centre origin + half (0x913AB6)
        const f32 start[3] = {origin.x, origin.y, origin.z};
        const f32 dir[3] = {direction.x, direction.y, direction.z};
        for (int i = 0; i < 3; i++) {
            const f32 along = dir[i] * length;
            const f32 vector = (along + start[i]) - start[i];
            half_[i] = vector * kHalf;
            centre_[i] = start[i] + half_[i];
            absHalf_[i] = std::fabs(half_[i]);
        }
    }

    bool node(const Aabb& box) const override { return !separated(box); }
    bool cell(const Aabb& box) const override { return !separated(box); }
    bool proxy(const Aabb& box) const override { return !separated(box); }

private:
    // Whether a lane of the exe's result is not zero: the segment is apart from `box` (widened by the extents)
    bool separated(const Aabb& source) const {
        f32 low[3] = {source.min.x, source.min.y, source.min.z};
        f32 high[3] = {source.max.x, source.max.y, source.max.z};
        if (widened_) {
            const f32 extent[3] = {extents_.x, extents_.y, extents_.z};
            for (int i = 0; i < 3; i++) {
                low[i] = low[i] - extent[i];
                high[i] = extent[i] + high[i];
            }
        }

        f32 halfSize[3], rel[3], reachBase[3];
        for (int i = 0; i < 3; i++) {
            const f32 top = minOf((centre_[i] + absHalf_[i]) + kTiny, high[i]);
            const f32 bottom = maxOf((centre_[i] - absHalf_[i]) - kTiny, low[i]);
            const f32 middle = (bottom + top) * kHalf;
            halfSize[i] = top - middle;
            rel[i] = centre_[i] - middle;
        }

        for (int i = 0; i < 3; i++) reachBase[i] = halfSize[i] * kTiny + absHalf_[i];

        for (int i = 0; i < 3; i++) {
            const int next = (i + 1) % 3;
            const int last = (i + 2) % 3;
            const f32 across = ((halfSize[i] + absHalf_[i]) - std::fabs(rel[i])) < 0.0f ? 1.0f : 0.0f;
            const f32 reach = (reachBase[next] * halfSize[last]) + (reachBase[last] * halfSize[next]);
            const f32 cross = rel[next] * half_[last] - half_[next] * rel[last];
            const f32 along = (reach - std::fabs(cross)) < 0.0f ? 1.0f : 0.0f;
            if (along + across != 0.0f) return true;
        }

        return false;
    }

    f32 centre_[3];
    f32 half_[3];
    f32 absHalf_[3];
    Vec3 extents_;
    bool widened_;
};

}  // namespace

void KdTree::walkSegment(Vec3 origin, Vec3 direction, f32 length, const KdFilter& filter, Vec3 extentsMin,
                         Vec3 extentsMax, std::vector<Body*>& out) {
    // The swept shape's half extents from its box (0x913A91..): max less half of min plus max
    const Vec3 extents{extentsMax.x - (extentsMin.x + extentsMax.x) * kHalf,
                       extentsMax.y - (extentsMin.y + extentsMax.y) * kHalf,
                       extentsMax.z - (extentsMin.z + extentsMax.z) * kHalf};
    const bool widened =
        !(std::fabs(extents.x) <= kNoExtent && std::fabs(extents.y) <= kNoExtent && std::fabs(extents.z) <= kNoExtent);

    // The segment's box, each side widened by the half extents
    const f32 start[3] = {origin.x, origin.y, origin.z};
    const f32 dir[3] = {direction.x, direction.y, direction.z};
    const f32 half[3] = {extents.x, extents.y, extents.z};
    Aabb box;
    f32 low[3], high[3];
    for (int i = 0; i < 3; i++) {
        const f32 end = dir[i] * length + start[i];
        const f32 difference = end - start[i];
        low[i] = (difference >= 0.0f ? start[i] : end) - half[i];
        high[i] = half[i] + (difference >= 0.0f ? end : start[i]);
    }

    box.min = {low[0], low[1], low[2]};
    box.max = {high[0], high[1], high[2]};

    // 0x913CB1: with two direction components of at most 1e-4 the segment is a box
    int small = 0;
    for (int i = 0; i < 3; i++)
        if (kTiny - std::fabs(dir[i]) >= 0.0f) small++;

    if (small > 1) {
        walkBox(box, filter, out);
        return;
    }

    walk(box, filter, SegmentProbe(origin, direction, length, extents, widened), out);
}

}  // namespace LyN::MotionLibrary
