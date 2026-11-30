#pragma once

#include <utility>
#include <vector>

#include "Gear/Types.h"
#include "MotionLibrary/Collision/KdTree.h"

// The broadphase ("Dynamic tree multi-threaded broad phase", 0x8E2610, vtable 0xCB2900;
// docs/formats/motion_library.md 8.3): the bodies' proxies, the pairs whose boxes overlap and pass
// the pair test (0x914970), sorted by their serials (the radix sort 0x8E3410 on serial B << 32 |
// serial A), the excluded pairs taken out (0x9377A0), and the difference with the last update's
// list (0x912970): the pairs added and removed.
//
// The proxies are in the k-d tree (KdTree.h, the exe's own: 0x8E2610), which the queries walk for their candidates in
// the tree's order, the box walk (vt+0x44, 0x9132D0) and the segment walk (vt+0x40, 0x913A60). [I] The pairs are found
// as before: each update tests every body that can make a pair (one that moves and isn't keyframed, or a zone)
// against every proxy; the pairs, their order and the difference are the tree's, since the list is sorted by the
// serials; only the cost differs (docs/deviations.md).
namespace LyN::MotionLibrary {

class Body;

// A pair (16 bytes): the dynamic body first, else the lower serial first (0x8E30C0)
struct PairEntry {
    Body* a = nullptr;
    Body* b = nullptr;
    u32 serialA = 0, serialB = 0;
};

class BroadPhase {
public:
    void add(Body& body);     // vt+4
    void remove(Body& body);  // vt+8 (0x9154B0)

    // vt+0x4C (0x913230), with the step stamp the world left (+4): the tree brought up to date (0x916A60), then the
    // pairs
    void update();

    // vt+0x54 (0x8E2B10): a proxy moved (a static one or not): the tree is refitted at the next update or flush
    void moved(bool isStatic) { tree_.moved(isStatic); }

    // vt+0x38 (0x914F10) with its flag set, which the engine's query runs make (0x6446D0): the tree brought up to date
    void flush() const { tree_.update(step); }

    // vt+0x44 (0x9132D0), vt+0x40 (0x913A60): the proxies a box, a segment (a box of half extents `extentsMin`..
    // `extentsMax` moved along it) meets and the filter passes, in the tree's order. The walks keep the node the last
    // one ended in and the tree's lazy work, so they are const only as the queries are
    void walkBox(const Aabb& box, const KdFilter& filter, std::vector<Body*>& out) const {
        tree_.walkBox(box, filter, out);
    }
    void walkSegment(Vec3 origin, Vec3 direction, f32 length, const KdFilter& filter, Vec3 extentsMin, Vec3 extentsMax,
                     std::vector<Body*>& out) const {
        tree_.walkSegment(origin, direction, length, filter, extentsMin, extentsMax, out);
    }

    // vt+0x20 / +0x24: this update's pairs; vt+0x30 / +0x34 the ones it lost; +0xAC the new ones
    const std::vector<PairEntry>& pairs() const { return current_; }
    const std::vector<PairEntry>& removed() const { return removed_; }
    const std::vector<PairEntry>& added() const { return added_; }

    // vt+0x50 (0x911FB0): a pair appended to this update's list, unsorted (the island manager's
    // re-validated pairs, so the next difference keeps them)
    void append(const PairEntry& pair) { current_.push_back(pair); }

    // vt+0x10 / +0x14 (0x911FF0 / 0x915450): a pair kept apart (the canonical entry's serials), and
    // allowed again
    void exclude(Body& a, Body& b);
    void include(Body& a, Body& b);

    // vt+0x18 (0x914930): the pair is kept apart (its key in the set +0x6E0, 0x9131A0)
    bool excluded(Body& a, Body& b) const;

    u32 step = 0;  // +4: the world's step counter at the last collide

    // The proxies, in the order they joined (the pair finder's)
    const std::vector<Body*>& proxies() const { return proxies_; }

    // 0x914970: whether a and b pair at this step (before their boxes)
    static bool test(const Body& bodyA, const Body& bodyB, u32 step);

    // 0x8E30C0: the pair's entry in its canonical order
    static PairEntry entry(Body& body, Body& other);

private:
    mutable KdTree tree_;
    std::vector<Body*> proxies_;
    std::vector<PairEntry> current_, old_, added_, removed_;
    std::vector<std::pair<u32, u32>> excluded_;  // sorted (serial A, serial B)

    // +0x6EC: the serials of the bodies removed since the last update, sorted
    std::vector<u32> gone_;
};

}  // namespace LyN::MotionLibrary
