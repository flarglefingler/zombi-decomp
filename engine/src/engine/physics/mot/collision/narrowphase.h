#pragma once

#include <map>
#include <memory>
#include <utility>
#include <vector>

#include "core/types.h"
#include "mot/collision/broadphase.h"
#include "mot/collision/contact.h"
#include "mot/collision/contact_record.h"

// The narrowphase ("Narrow Phase", 0x88AFC0; docs/formats/motion_library.md 3, 8.4): a record per
// pair of bodies in contact, found by the pair's serials (a tree in the exe, 0x88CC60), and each
// update's new records, sorted by (serial A, serial B) (qsort with 0x88CD70), which the islands
// take.
namespace mot {

class Body;

class NarrowPhase {
public:
    NarrowPhase();
    ~NarrowPhase();
    NarrowPhase(const NarrowPhase&) = delete;
    NarrowPhase& operator=(const NarrowPhase&) = delete;

    // 0x88CB10: the records of the pairs the broadphase lost, when body A moves and is awake (a
    // sleeping body keeps its records), taken out; the caller splits their islands then frees them
    std::vector<std::unique_ptr<ContactRecord>> drop(const std::vector<PairEntry>& removed);
    // 0x88B9A0: every pair of the broadphase's list collided (0x88BA60 -> 0x88D0B0, in the list's
    // order); the records made this update sorted and linked into their bodies' lists
    void run(const std::vector<PairEntry>& pairs);
    // 0x88C800: every record of a body taken out (the body leaves the world)
    std::vector<std::unique_ptr<ContactRecord>> removeBody(Body& body);

    // +0x1C / +0x20: this update's new records, sorted
    const std::vector<ContactRecord*>& newRecords() const { return newRecords_; }
    ContactRecord* find(u32 serialA, u32 serialB) const;
    u32 step = 0;  // +0x9C

private:
    void collide(const PairEntry& pair);  // 0x88D0B0
    std::unique_ptr<ContactRecord> take(u32 serialA, u32 serialB);

    std::map<std::pair<u32, u32>, std::unique_ptr<ContactRecord>> records_;
    std::vector<ContactRecord*> newRecords_;
    std::vector<Contact> buffer_;  // the worker's 500 contacts (+0x40)
};

}  // namespace mot
