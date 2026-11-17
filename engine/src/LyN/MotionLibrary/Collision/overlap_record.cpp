#include "MotionLibrary/Collision/overlap_record.h"

#include <algorithm>

#include "MotionLibrary/Body.h"

namespace LyN::MotionLibrary {

namespace {

void link(std::vector<OverlapRecord*>& ring, OverlapRecord* r) {
    if (ring.empty())
        ring.push_back(r);
    else
        ring.insert(ring.begin() + 1, r);
}

void unlink(std::vector<OverlapRecord*>& ring, OverlapRecord* r) {
    auto it = std::find(ring.begin(), ring.end(), r);
    if (it == ring.end()) return;
    if (it == ring.begin() && ring.size() > 1) {
        // The head was r: the new head is r's previous, the ring's last
        ring.front() = ring.back();
        ring.pop_back();
        return;
    }

    ring.erase(it);
}

}  // namespace

i32 OverlapRecord::find(u16 a, u16 b) const {
    for (size_t i = 0; i < pairs.size(); i++)
        if (u16(pairs[i]) == a && u16(pairs[i] >> 16) == b) return i32(i);
    return -1;
}

void OverlapRecord::removeAt(u32 i) {
    pairs[i] = pairs.back();
    pairs.pop_back();
}

void linkOverlap(OverlapRecord& r) {
    link(r.bodyA->overlaps, &r);
    link(r.bodyB->overlaps, &r);
}

void unlinkOverlap(OverlapRecord& r) {
    unlink(r.bodyA->overlaps, &r);
    unlink(r.bodyB->overlaps, &r);
}

}  // namespace LyN::MotionLibrary
