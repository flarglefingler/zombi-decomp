#pragma once

#include <map>
#include <memory>
#include <utility>
#include <vector>

#include "Gear/Core/Types.h"
#include "MotionLibrary/Collision/Broadphase.h"
#include "MotionLibrary/Collision/contact.h"
#include "MotionLibrary/Collision/contact_record.h"

// The narrowphase ("Narrow Phase", 0x88AFC0; docs/formats/motion_library.md 3, 8.4): a record per
// pair of bodies in contact, found by the pair's serials (a tree in the exe, 0x88CC60), and each
// update's new records, sorted by (serial A, serial B) (qsort with 0x88CD70), which the islands
// take. A pair with a zone (a phantom body) gets an overlap record instead (8.6,
// MotionLibrary/Collision/overlap_record.h), in a second tree (+0x28).
namespace LyN::MotionLibrary {

class Body;
struct OverlapRecord;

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

    // The zones' overlaps (MotionLibrary/Collision/narrowphase_overlaps.cpp)
    void createOverlap(const PairEntry& pair);                     // 0x88DF90
    void updateOverlap(const PairEntry& pair, OverlapRecord& r);  // 0x88D900
    void freeParted();        // 0x88BFE0
    void fileNewOverlaps();   // 0x88CF30
    void sweepOverlaps();     // 0x88C4C0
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

}  // namespace LyN::MotionLibrary
