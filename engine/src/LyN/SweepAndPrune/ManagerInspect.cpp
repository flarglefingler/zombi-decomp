// ManagerInspect (source): what a tool reads of the sweep-and-prune manager: its words, in the order
// tools/snp_golden.py reads the exe's (the counts, the three lists' endpoints, the slots, the queue, the suspended
// references, each reference's flags, slot, boxes and pairs, then the pair bits). Specified by
// docs/formats/sweep_and_prune.md.
#include <cstring>

#include "SweepAndPrune/Manager.h"

namespace LyN::SweepAndPrune {

namespace {

u32 floatBits(f32 value) {
    u32 bits;
    std::memcpy(&bits, &value, sizeof bits);
    return bits;
}

}  // namespace

std::vector<u32> Manager::dump(const std::function<u32(const Reference*)>& serial) const {
    std::vector<u32> words;
    words.push_back(endpointCount_);
    words.push_back(endpointCapacity_);
    words.push_back(axisCount_);

    for (const std::unique_ptr<Axis>& axis : axes_) {
        for (u32 index = 0; index < endpointCount_; index++) {
            const Endpoint& endpoint = axis->endpoints()[index];
            words.push_back(serial(endpoint.reference));
            words.push_back(u32(endpoint.value));
            words.push_back(endpoint.flags);
        }
    }

    for (const std::unique_ptr<Reference>& reference : references_)
        words.push_back(reference ? serial(reference.get()) : 0);

    for (const std::vector<Reference*>* list : {&queue_, &suspended_}) {
        words.push_back(u32(list->size()));
        for (const Reference* reference : *list) words.push_back(serial(reference));
    }

    for (const std::unique_ptr<Reference>& reference : references_) {
        if (!reference) continue;

        words.push_back(reference->flags_);
        words.push_back(reference->slot_);
        for (u32 axis = 0; axis < 3; axis++) words.push_back(floatBits(reference->min_[axis]));
        for (u32 axis = 0; axis < 3; axis++) words.push_back(floatBits(reference->max_[axis]));
        for (u32 axis = 0; axis < 3; axis++) words.push_back(floatBits(reference->sortedMin_[axis]));
        for (u32 axis = 0; axis < 3; axis++) words.push_back(floatBits(reference->sortedMax_[axis]));

        words.push_back(u32(reference->pairs_.size()));
        for (const Reference* pair : reference->pairs_) words.push_back(serial(pair));
    }

    words.insert(words.end(), pairBits_.begin(), pairBits_.end());
    return words;
}

}  // namespace LyN::SweepAndPrune
