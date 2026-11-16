#include "MotionLibrary/body_overlaps.h"

#include "MotionLibrary/body.h"
#include "MotionLibrary/Collision/overlap_record.h"

namespace LyN::MotionLibrary {

u32 bodyOverlaps(const Body& body, std::vector<BodyOverlap>& out) {
    u32 n = 0;
    for (const OverlapRecord* r : body.overlaps) {
        // 0x9039A0: the other body is B unless the body is B
        Body* self = const_cast<Body*>(&body);
        out.push_back({self, r->bodyA == &body ? r->bodyB : r->bodyA, r->state, u32(r->pairs.size())});
        n++;
    }

    return n;
}

}  // namespace LyN::MotionLibrary
