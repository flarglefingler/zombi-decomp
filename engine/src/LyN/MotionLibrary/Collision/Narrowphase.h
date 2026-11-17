#pragma once

#include <map>
#include <memory>
#include <utility>
#include <vector>

#include "Gear/Types.h"
#include "MotionLibrary/Collision/Broadphase.h"
#include "MotionLibrary/Collision/Contacts.h"
#include "MotionLibrary/Math.h"

// Narrowphase (header): the narrowphase and the types it hands to the pair routines.
//   - NarrowPhase: the contact records and the zones' overlap records of the pairs the broadphase reports, updated
//     once per step (0x88AFC0).
//   - collideShapes: the pair routine by shape type (0x906720's table), with the swapped orders.
//   - FilterMasks and collisionFilter: whether two blocks of masks let their bodies collide (0x88B750).
//   - CollisionPair: two shapes with their world frames, as the routines take them.
// Was: narrowphase.h (NarrowPhase), collision_dispatcher.h (collideShapes), collision_filter.h (FilterMasks,
// collisionFilter), collision_pair.h (CollisionPair).
// Specified in docs/formats/motion_library.md 3, 8.2, 8.4, 8.5, 8.6.

namespace LyN::MotionLibrary {

class Body;
struct OverlapRecord;
class Shape;
struct CollisionPair;

// The narrowphase ("Narrow Phase", 0x88AFC0; docs/formats/motion_library.md 3, 8.4): a record per
// pair of bodies in contact, found by the pair's serials (a tree in the exe, 0x88CC60), and each
// update's new records, sorted by (serial A, serial B) (qsort with 0x88CD70), which the islands
// take. A pair with a zone (a phantom body) gets an overlap record instead (8.6,
// MotionLibrary/Collision/overlap_record.h), in a second tree (+0x28).
class NarrowPhase {
public:
    NarrowPhase();
    ~NarrowPhase();
    NarrowPhase(const NarrowPhase&) = delete;
    NarrowPhase& operator=(const NarrowPhase&) = delete;

    // 0x88CB10: the records of the pairs the broadphase lost, when body A moves and is awake (a
    // sleeping body keeps its records), taken out; the caller splits their islands then frees them
    std::vector<std::unique_ptr<ContactRecord>> drop(const std::vector<PairEntry>& removed);

    // 0x88B9A0: the overlap records whose bodies parted freed (0x88BFE0); every pair of the
    // broadphase's list collided (0x88BA60 -> 0x88D0B0, in the list's order) or, with a zone, its
    // overlap recorded; the contact records made this update sorted and linked into their bodies'
    // lists (0x88CDB0), the overlap records linked and filed (0x88CF30), the untouched ones parted
    // (0x88C4C0)
    void run(const std::vector<PairEntry>& pairs);

    // 0x88C800: every record of a body taken out (the body leaves the world): its contact records
    // returned; its overlap records unlinked and freed
    std::vector<std::unique_ptr<ContactRecord>> removeBody(Body& body);
    OverlapRecord* findOverlap(u32 serialA, u32 serialB) const;

    // +0x1C / +0x20: this update's new records, sorted
    const std::vector<ContactRecord*>& newRecords() const { return newRecords_; }
    ContactRecord* find(u32 serialA, u32 serialB) const;
    u32 step = 0;  // +0x9C

private:
    void collide(const PairEntry& pair);  // 0x88D0B0
    std::unique_ptr<ContactRecord> take(u32 serialA, u32 serialB);

    // The zones' overlaps (MotionLibrary/Collision/Narrowphase.cpp)
    void createOverlap(const PairEntry& pair);                     // 0x88DF90
    void updateOverlap(const PairEntry& pair, OverlapRecord& record);  // 0x88D900
    void freeParted();                // 0x88BFE0
    void fileNewOverlaps();           // 0x88CF30
    void sweepOverlaps();             // 0x88C4C0
    void removeOverlaps(Body& body);  // 0x88C800's second loop

    std::map<std::pair<u32, u32>, std::unique_ptr<ContactRecord>> records_;
    std::vector<ContactRecord*> newRecords_;
    std::vector<Contact> buffer_;  // the worker's 500 contacts (+0x40)

    // +0x28: the overlap records' tree, ordered by (serial B, serial A) (0x88CC60's comparison)
    std::map<std::pair<u32, u32>, std::unique_ptr<OverlapRecord>> overlaps_;

    // The workers' lists of the overlap records made this run (+0x10 of each), in the order they
    // were made: filed by 0x88CF30
    std::vector<std::unique_ptr<OverlapRecord>> newOverlaps_;
};

// The pair routines by shape type (0x906720 fills the table, 0x88C150 reads it: table[A.type × 8 +
// B.type], types 2..7; docs/formats/motion_library.md 8.4). A pair whose routine is written for
// the other order calls it with the pair swapped and swaps the contacts back (0x90F220). Returns
// the contacts' count, at most `maxContacts`.
//
// [I] Every pair is in but type 7's (the heightfield's: no .mtn shape is of that type), which gives
// no contact (docs/deviations.md T53).
u32 collideShapes(const CollisionPair& pair, Contact* out, u32 maxContacts);

// A block of masks: a proxy's ORs or a shape entry's (group bit, rules, local group bit, local rules)
struct FilterMasks {
    u64 group = 0;
    u64 rules = 0;
    u32 localGroup = 0;
    u32 localRules = 0;
};

// 0x88B750: whether two blocks of masks (a proxy's ORs or a shape entry's: group bit, rules, local
// group bit, local rules) let their bodies collide (docs/formats/motion_library.md 8.2). Two bodies
// of different entities need a group in the other's rules; of one entity, their local groups and
// rules too, or those alone when `localOnly` (never set).
inline bool collisionFilter(const FilterMasks& a, const FilterMasks& b, bool sameEntity, bool localOnly) {
    const bool groupsAllow = (a.rules & b.group) != 0 || (b.rules & a.group) != 0;
    const bool localGroupsAllow = (a.localGroup & b.localRules) != 0 || (a.localRules & b.localGroup) != 0;
    if (!sameEntity) return groupsAllow;
    if (localOnly) return localGroupsAllow;

    return groupsAllow && localGroupsAllow;
}

// Two shapes as the narrowphase hands them to a pair routine (0x88D0B0's block at [EBP−0x150],
// 0x90 bytes): each shape's frame in the world (its body's transform composed with its entry's
// local one, 0x88C690), the shapes, and two switches: the coplanar-patch filter of the mesh
// routines (+0x88, always set) and the hulls' edge-edge axes (+0x89, from either body's +0x6E
// flag 0x40).
struct CollisionPair {
    Frame frameA;                   // +0
    Frame frameB;                   // +0x40
    const Shape* shapeA = nullptr;  // +0x80
    const Shape* shapeB = nullptr;  // +0x84
    bool patchFilter = true;        // +0x88
    bool edgeAxes = false;          // +0x89

    // A swapped routine's view: the frames and shapes exchanged, the switches kept (0x904B00)
    CollisionPair swapped() const { return {frameB, frameA, shapeB, shapeA, patchFilter, edgeAxes}; }
};

}  // namespace LyN::MotionLibrary
