#include "MotionLibrary/Collision/gjk_box_segment.h"

#include "MotionLibrary/Collision/gjk.h"

namespace LyN::MotionLibrary {

namespace {

// 0x899D40's supports, inlined there: the box's corner furthest along −d (the signs of −d in the
// box's frame: feature bits 0x100 x, 0x10 y, 0x1 z negative), the segment's end furthest along d
// (its second when (p1 − p0)·d > 0)
struct BoxSegmentSupport {
    const Frame& box;
    V4 he;
    const V4* segment;

    GjkPoint first() const {
        // the corner (+, +, +) and the segment's first end
        return {0, 0, box.apply(V4{he.x, he.y, he.z, 0.0f}), segment[0]};
    }

    GjkPoint along(V4 dir) const {
        // 0x899F88
        const V4 local = rowDots(box.rotation(), -dir);
        const f32 s = dot3(segment[1] - segment[0], dir);
        u32 feature = 0;

        if (local.x < 0.0f) feature = 0x100;
        if (local.z < 0.0f) feature |= 0x1;
        if (local.y < 0.0f) feature |= 0x10;
        const u32 end = 0.0f < s ? 1u : 0u;
        const V4 corner{feature & 0xF00 ? -he.x : he.x, feature & 0xF0 ? -he.y : he.y, feature & 0xF ? -he.z : he.z,
                        0.0f};

        return {feature, end, box.apply(corner), segment[end]};
    }
};

}  // namespace

GjkResult gjkBoxSegment(const Frame& box, V4 he, const V4 segment[2], i32 maxIterations) {
    // 0x899D40
    return runGjk(BoxSegmentSupport{box, he, segment}, maxIterations);
}

}  // namespace LyN::MotionLibrary
