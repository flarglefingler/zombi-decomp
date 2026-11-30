#pragma once

#include <array>
#include <functional>
#include <memory>
#include <unordered_set>
#include <vector>

#include "SweepAndPrune/Axis.h"
#include "SweepAndPrune/Body.h"
#include "SweepAndPrune/Reference.h"

// Manager (header): LyN's sweep-and-prune broadphase for the collision objects and the characters (the exe's SnP
// manager, 0x48 bytes, made by 0xB7ED10 and 0xB7EF30; the exe has one, index 0, which `SNP_SizeColmapZDM` sizes;
// docs/formats/sweep_and_prune.md).
//   - Every body that collides has a reference (Reference.h) holding its box. The manager keeps three sorted lists of
//     the references' endpoints, one a world axis (Axis.h), and a bit for each pair of references and each axis
//     saying whether their boxes overlap on it. Two references overlap when all three bits are set; each then holds
//     the other in its list of pairs, which the DYN reads (0x7B8F60).
//   - A reference whose box changed is queued (0xB7F990). The queue is emptied by a flush (0xB85B00, called by the
//     DYN's pair query and the world's forced apply 0x601E90): each reference in turn takes the first place of the
//     queue (the last one takes the place of the one served), its endpoints take their values from where its body
//     is then and sort into place, and each swap of two neighbours changes the pairs.
//   - A reference of a body that stops colliding is suspended (0xBB66D0), not freed: it stays in the lists with its
//     pairs, flagged, and the next reference made takes the first suspended one. The frame frees one suspended
//     reference while more than ten are kept (0xB7F900).
// [I] The exe holds a mutex around each of these (0xB7EF30 makes it); the engine's callers are one thread's.

namespace LyN::SweepAndPrune {

class Manager : public std::enable_shared_from_this<Manager> {
public:
    // 0xB7ED10, 0xB7EF30(id 0, three axes, `references * 2` endpoints, not sorted every frame): the exe's has 3600
    // references (default.cfg `SNP_SizeColmapZDM`)
    explicit Manager(u32 references);
    ~Manager();
    Manager(const Manager&) = delete;
    Manager& operator=(const Manager&) = delete;

    // 0xBB6C40: a reference, the first suspended one or a new one at the end of the lists, queued
    Reference* referenceMake();

    // 0xBB66D0: the reference suspended (flag 0), or freed (flag 1: its pairs and endpoints removed, the memory given
    // back). The pointer is not valid after a free.
    void referenceSuspend(Reference& reference);
    void referenceDestroy(Reference& reference);

    // 0xB7FCC0 and 0xB7FC80 (every owner calls both): the positions the reference follows; null stops following
    void anchorSet(Reference& reference, const Anchor* anchor);

    // 0xB7F990: the reference queued for the next flush, or taken out of the queue
    void queueSet(Reference& reference, bool queued);

    // 0xB85B00: the queue served
    void flush();

    // The owners' side. 0x6B9FF0 / 0x74FE20 (the modifier's making): a reference made and linked, without a box
    void bodyCreate(Body& body);

    // 0x6B9830 / 0x74DA40: a body's reference made (with its positions, owner and box) or, when it
    // stops applying, suspended
    void bodyApply(Body& body, bool applies);

    // 0x6B9A50 / 0x74DE10 (and 0x610470): the body's reference freed and the body out of the changed list
    void bodyDestroy(Body& body);

    // The tail of 0x6B3CB0 / 0x74D4E0: the body's reference takes the box (nine floats: the unused three, the low
    // corner, the high corner) and is queued; nothing when the body has no reference
    void boxSet(Body& body, const f32* nineFloats);

    // 0x60CE30: the body's object moved: the body joins the list the next box update serves, once
    void bodyChanged(Body& body);

    // [I] Whether the manager made a reference for the body and has not freed it (the pointer is only compared): what
    // an owner that may have outlived its body asks before it calls the manager (the exe's modifier owns its body)
    bool bodyKnown(const Body* body) const { return bodies_.count(body) != 0; }

    // 0x60FF40: the changed bodies' box updates in the order they joined, then the list is empty
    void bodiesUpdate();

    // 0xB7F900 (the frame): one suspended reference freed while more than ten are kept
    void trim();

    // The exe's counts
    u32 endpointCount() const { return endpointCount_; }
    u32 referenceCapacity() const { return u32(references_.size()); }
    u32 axisCount() const { return axisCount_; }
    const std::vector<Reference*>& queue() const { return queue_; }
    const std::vector<Reference*>& suspended() const { return suspended_; }

    // What a tool reads: the manager's words (ManagerInspect.cpp), `serial` naming a reference
    std::vector<u32> dump(const std::function<u32(const Reference*)>& serial) const;

private:
    friend class Axis;

    // 0xB85C90: one reference's endpoints sorted, its box swept first when it follows an old position
    void referenceUpdate(Reference& reference);

    // 0xB85430, 0xB85380: the box of a reference with an old position, swept over the frame, and put back
    void boxSweep(Reference& reference);
    void boxRestore(Reference& reference);

    // 0xB7FA90: the reference in the list of suspended ones, or out of it
    void suspendSet(Reference& reference, bool suspended);

    // 0x610DC0: the first entry equal to `value` out of the vector, the last entry moved into its place
    static void pairRemove(std::vector<Reference*>& list, const Reference* value);

    // 0xBB6AC0: the reference out of the pairs it is in
    void pairsRemoveOf(Reference& reference);

    // 0xBB6BF0: `count` suspended references freed, the first ones
    void suspendedDestroy(u32 count);

    // 0xBC1660: the bits of the pair (a, b), on the axes selected, set or cleared; the number of axes set before
    // and after
    struct PairCounts {
        u16 before = 0;
        u16 after = 0;
    };
    PairCounts pairBitsUpdate(u32 slotA, u32 slotB, bool add, const std::array<bool, 3>& axes);

    std::vector<std::unique_ptr<Reference>> references_;  // +0x20: by slot
    std::vector<std::unique_ptr<Reference>> lost_;  // a slot taken twice when the lists are full: the exe leaks
    std::vector<std::unique_ptr<Axis>> axes_;  // +0x28, +0x2C, +0x30
    std::vector<u32> pairBits_;  // +0x24: three bits a pair
    std::vector<Reference*> suspended_;  // +0x00 (the vector's pointer, +0x04 its count)
    std::vector<Reference*> queue_;  // +0x0C (+0x10)
    std::unordered_set<const Body*> bodies_;              // the bodies that have had a reference made
    std::vector<Body*> changedBodies_;  // the world's +0x4204 (+0x4208): the objects that moved
    u32 endpointCount_ = 0;  // +0x18
    u32 endpointCapacity_ = 0;  // +0x1C
    u32 axisCount_ = 0;  // +0x1E
};

}  // namespace LyN::SweepAndPrune
