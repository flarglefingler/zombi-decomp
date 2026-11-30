// Manager (source): the sweep-and-prune manager, transcribed from ZOMBI.exe function by function (addresses below),
// built with -ffp-contract=off like the exe's scalar SSE.
//   The set-up (0xB7ED10, 0xB7EF30), a reference made (0xBB6C40) and freed or suspended (0xBB66D0, 0xBB6AC0), the
//   suspended list (0xB7FA90), the queue (0xB7F990), the positions (0xB7FCC0, 0xB7FC80), the flush (0xB85B00) over a
//   reference's update (0xB85C90 with the swept box 0xB85430, 0xB85380), the pair bits (0xBC1660) and the frame's
//   trim (0xB7F900, 0xBB6BF0).
// Specified by docs/formats/sweep_and_prune.md.
#include "SweepAndPrune/Manager.h"

#include <algorithm>

namespace LyN::SweepAndPrune {

namespace {

// The most endpoints a manager's lists hold (0xB7EF30 clamps the size to a 16-bit count) and the fewest (8)
constexpr u32 kMaxEndpoints = 0xFFFF;
constexpr u32 kMinEndpoints = 8;

// The suspended references the frame keeps (0xB7F900: more than this and one is freed)
constexpr size_t kSuspendedKept = 10;

constexpr u32 kAxes = 3;

}  // namespace

Manager::Manager(u32 references) {
    // 0xB7ED10 (the fields zero), 0xB7EF30(id 0, x, y and z axes, 2 * references endpoints)
    u32 size = references * 2;
    if (size > kMaxEndpoints) size = kMaxEndpoints;
    endpointCapacity_ = size < kMinEndpoints + 1 ? kMinEndpoints : size;

    const u32 slots = endpointCapacity_ >> 1;
    references_.resize(slots);
    for (u32 axis = 0; axis < kAxes; axis++) {
        axes_.push_back(std::make_unique<Axis>(*this, axis, endpointCapacity_));
        axisCount_++;
    }

    pairBits_.assign((((slots * (slots - 1)) >> 6) + 1) * 3, 0);
}

Manager::~Manager() = default;

Reference* Manager::referenceMake() {
    // 0xBB6C40
    if (suspended_.empty()) {
        // The first free slot, or the last when none is free
        u32 slot = 0;
        while (references_[slot] != nullptr && slot < references_.size() - 1) slot++;

        if (references_[slot]) lost_.push_back(std::move(references_[slot]));
        references_[slot] = std::make_unique<Reference>();
        Reference& reference = *references_[slot];
        reference.slot_ = u16(slot);

        for (std::unique_ptr<Axis>& axis : axes_) axis->endpointsAdd(reference);
        endpointCount_ += 2;
        queueSet(reference, true);
        return &reference;
    }

    // The first suspended reference again, with nothing of its last owner's but its boxes and pairs
    Reference& reference = *suspended_.front();
    suspendSet(reference, false);
    anchorSet(reference, nullptr);
    reference.owner = nullptr;
    reference.modifier = nullptr;
    queueSet(reference, true);
    return &reference;
}

void Manager::referenceSuspend(Reference& reference) {
    // 0xBB66D0 with flag 0
    suspendSet(reference, true);
}

void Manager::referenceDestroy(Reference& reference) {
    // 0xBB66D0 with flag 1: out of the lists of suspended and queued references, out of its pairs and of the axes,
    // and its slot free
    suspendSet(reference, false);
    queueSet(reference, false);
    pairsRemoveOf(reference);

    for (std::unique_ptr<Axis>& axis : axes_) axis->endpointsRemove(reference);
    endpointCount_ -= 2;

    std::unique_ptr<Reference>& slot = references_[reference.slot_];
    slot.reset();
}

void Manager::anchorSet(Reference& reference, const Anchor* anchor) {
    // 0xB7FCC0 (the current position: the endpoints add it from now on, or stop) and 0xB7FC80 (the old position, and
    // the flag that sweeps the box)
    for (std::unique_ptr<Axis>& axis : axes_) axis->offsetSet(reference, anchor != nullptr);

    reference.anchor_ = anchor;
    if (anchor) {
        reference.flags_ = reference.flags_ | referenceFlag::kSweeps;
    } else {
        reference.flags_ = reference.flags_ & ~referenceFlag::kSweeps;
    }
}

void Manager::queueSet(Reference& reference, bool queued) {
    // 0xB7F990 (under the manager's mutex)
    if (queued) {
        if (reference.flags_ & referenceFlag::kQueued) return;

        reference.flags_ = reference.flags_ | referenceFlag::kQueued;
        if ((reference.flags_ & referenceFlag::kSuspended) == 0) queue_.push_back(&reference);
        return;
    }

    if ((reference.flags_ & referenceFlag::kQueued) == 0) return;

    reference.flags_ = reference.flags_ & ~referenceFlag::kQueued;
    pairRemove(queue_, &reference);
}

void Manager::suspendSet(Reference& reference, bool suspended) {
    // 0xB7FA90
    if (suspended) {
        if (reference.flags_ & referenceFlag::kSuspended) return;

        if (reference.flags_ & referenceFlag::kQueued) pairRemove(queue_, &reference);
        reference.flags_ = reference.flags_ | referenceFlag::kSuspended;
        suspended_.push_back(&reference);
        return;
    }

    if ((reference.flags_ & referenceFlag::kSuspended) == 0) return;

    if (reference.flags_ & referenceFlag::kQueued) queue_.push_back(&reference);
    reference.flags_ = reference.flags_ & ~referenceFlag::kSuspended;
    pairRemove(suspended_, &reference);
}

void Manager::flush() {
    // 0xB85B00 (under the manager's mutex): the first of the queue served and taken out until none is left; taking
    // one out puts the last in its place
    while (!queue_.empty()) {
        Reference& reference = *queue_.front();
        referenceUpdate(reference);
        queueSet(reference, false);
    }
}

void Manager::bodyApply(Body& body, bool applies) {
    // 0x6B9830, 0x74DA40 (the owners test their object's flags before): a reference made, linked to the body's
    // positions and owners, and its box taken; or the body's reference suspended
    if (!applies) {
        if (!body.reference) return;

        referenceSuspend(*body.reference);
        body.reference = nullptr;
        return;
    }

    if (body.reference) return;

    bodyCreate(body);
    body.boxUpdate();
}

void Manager::bodyCreate(Body& body) {
    // 0x6B9FF0, 0x74FE20 (the modifier's making): a reference made, linked to the body's positions and owners, with
    // no box of its own yet
    if (body.reference) return;

    Reference* reference = referenceMake();
    bodies_.insert(&body);
    body.reference = reference;
    body.manager = this;
    anchorSet(*reference, &body);
    reference->owner = &body;
    reference->modifier = &body;
}

void Manager::bodyDestroy(Body& body) {
    // 0x6B9A50 / 0x74DE10: BB66D0(reference, 1); 0x610470 takes the object out of the changed list
    bodies_.erase(&body);
    if (body.reference) {
        referenceDestroy(*body.reference);
        body.reference = nullptr;
    }

    if (body.changed) {
        for (size_t index = 0; index < changedBodies_.size(); index++) {
            if (changedBodies_[index] != &body) continue;

            // 0x6425F0: the last takes its place
            changedBodies_[index] = changedBodies_.back();
            changedBodies_.pop_back();
            break;
        }

        body.changed = false;
    }
}

void Manager::boxSet(Body& body, const f32* nineFloats) {
    // 0x6B3CB0, 0x74D4E0: B7FB60 on the reference, then B7F990(reference, 1)
    if (!body.reference) return;

    body.reference->boxSet(nineFloats);
    queueSet(*body.reference, true);
}

void Manager::bodyChanged(Body& body) {
    // 0x60CE30
    if (body.changed) return;

    changedBodies_.push_back(&body);
    body.changed = true;
}

void Manager::bodiesUpdate() {
    // 0x60FF40: each changed body's box update (vt+0x64), the flag cleared after it
    for (size_t index = 0; index < changedBodies_.size(); index++) {
        Body& body = *changedBodies_[index];
        body.boxUpdate();
        body.changed = false;
    }

    changedBodies_.clear();
}

void Manager::referenceUpdate(Reference& reference) {
    // 0xB85C90
    const bool sweeps = (reference.flags_ & referenceFlag::kSweeps) != 0;
    if (sweeps) boxSweep(reference);

    for (std::unique_ptr<Axis>& axis : axes_) axis->update(reference);

    if (sweeps) boxRestore(reference);
}

void Manager::boxSweep(Reference& reference) {
    // 0xB85430: the box over the frame: the union of the box where the old position put it last time and where the
    // current one puts it now, taken back into the body's space by the current position. What the box was is kept
    // (+0x50, +0x5C) for the next sort and for boxRestore.
    const Gear::Vec3 position = reference.anchor_->position();
    const Gear::Vec3 oldPosition = reference.anchor_->oldPosition();
    const std::array<f32, 3> now{position.x, position.y, position.z};
    const std::array<f32, 3> before{oldPosition.x, oldPosition.y, oldPosition.z};

    std::array<f32, 3> newMin;
    std::array<f32, 3> newMax;
    for (u32 axis = 0; axis < 3; axis++) {
        const f32 sortedMin = reference.sortedMin_[axis] + before[axis];
        const f32 sortedMax = reference.sortedMax_[axis] + before[axis];
        f32 currentMin = reference.min_[axis] + now[axis];
        f32 currentMax = reference.max_[axis] + now[axis];

        if (0.0f <= currentMin - sortedMin) currentMin = sortedMin;
        if (0.0f <= sortedMax - currentMax) currentMax = sortedMax;

        newMin[axis] = currentMin;
        newMax[axis] = currentMax;
    }

    reference.sortedMin_ = reference.min_;
    reference.sortedMax_ = reference.max_;
    for (u32 axis = 0; axis < 3; axis++) {
        reference.min_[axis] = newMin[axis] - now[axis];
        reference.max_[axis] = newMax[axis] - now[axis];
    }
}

void Manager::boxRestore(Reference& reference) {
    // 0xB85380
    reference.min_ = reference.sortedMin_;
    reference.max_ = reference.sortedMax_;
}

void Manager::pairRemove(std::vector<Reference*>& list, const Reference* value) {
    // 0x610DC0
    for (size_t index = 0; index < list.size(); index++) {
        if (list[index] != value) continue;

        if (index + 1 < list.size()) list[index] = list.back();
        list.pop_back();
        return;
    }
}

void Manager::pairsRemoveOf(Reference& reference) {
    // 0xBB6AC0: for every other reference in a slot, the pair's bits cleared on all axes, and the pair, if it was
    // one, out of both lists
    const std::array<bool, 3> allAxes{true, true, true};
    for (u32 slot = 0; slot < references_.size(); slot++) {
        if (reference.slot_ == slot || !references_[slot]) continue;

        const PairCounts counts = pairBitsUpdate(reference.slot_, slot, false, allAxes);
        if (counts.before == axisCount_) {
            pairRemove(references_[slot]->pairs_, &reference);
            pairRemove(reference.pairs_, references_[slot].get());
        }
    }
}

void Manager::trim() {
    // 0xB7F900 for the manager of id 0 (the exe's only one, `*local_c = 1` at 0xB7F3C3, which sorts nothing every
    // frame: its sort 0xB85950 is for the others)
    if (kSuspendedKept < suspended_.size()) suspendedDestroy(1);
}

void Manager::suspendedDestroy(u32 count) {
    // 0xBB6BF0
    while (count != 0 && !suspended_.empty()) {
        referenceDestroy(*suspended_.front());
        count--;
    }
}

Manager::PairCounts Manager::pairBitsUpdate(u32 slotA, u32 slotB, bool add, const std::array<bool, 3>& axes) {
    // 0xBC1660: three bits a pair, one a world axis, in the triangle of pairs (low slot, high slot)
    const u32 low = std::min(slotA, slotB);
    const u32 high = std::max(slotA, slotB);
    const u32 slots = endpointCapacity_ >> 1;
    const u32 pairIndex = ((slots * low - (((low + 1) * (low + 1) - (low + 1)) >> 1)) - 1 + (high - low)) * 3;

    u32 wordIndex = pairIndex >> 5;
    u32 bitIndex = pairIndex & 0x1F;

    PairCounts counts;
    const auto touch = [&](u32 mask, bool axis) {
        u32& word = pairBits_[wordIndex];
        const bool wasSet = (word & mask) != 0;
        if (add && axis) word = word | mask;
        if (!add && axis) word = word & ~mask;
        const bool isSet = (word & mask) != 0;
        counts.before = u16(counts.before + (wasSet ? 1 : 0));
        counts.after = u16(counts.after + (isSet ? 1 : 0));
    };

    u32 mask = 1u << bitIndex;
    touch(mask, axes[0]);

    // The next bit: in the same word, or the first of the next
    bitIndex = bitIndex + 1;
    if ((bitIndex & 0x20) == 0) {
        mask = mask << 1;
    } else {
        bitIndex = 0;
        wordIndex++;
        mask = 1;
    }

    touch(mask, axes[1]);

    if (((bitIndex + 1) & 0x20) == 0) {
        mask = mask << 1;
    } else {
        wordIndex++;
        mask = 1;
    }

    touch(mask, axes[2]);
    return counts;
}

}  // namespace LyN::SweepAndPrune
