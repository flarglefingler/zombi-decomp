// Axis (source): one sorted list of the manager's endpoints, transcribed from ZOMBI.exe (0xBB6580, 0xBB68A0,
// 0xB85DA0, 0xB85B80, 0xB85C00, 0xB850E0, 0xB85F10), built with -ffp-contract=off like the exe's scalar SSE.
// Specified by docs/formats/sweep_and_prune.md.
#include "SweepAndPrune/Axis.h"

#include <algorithm>

#include "SweepAndPrune/Manager.h"

namespace LyN::SweepAndPrune {

namespace {

// The scale of the endpoints' values: the coordinate times this, as an integer (the constant at 0xC6B154)
constexpr f32 kValueScale = 100.0f;

// CVTTSS2SI: the integer the float truncates to, 0x80000000 when it does not fit
i32 truncateToInt(f32 value) {
    if (!(value > -2147483904.0f && value < 2147483648.0f)) return INT32_MIN;
    return i32(value);
}

}  // namespace

void Axis::valueMake(Endpoint& endpoint) const {
    // 0xB85F10: the coordinate of the box, with the position added when the endpoint has the offset flag, times 100,
    // truncated; the two ends of the integers are one in, so that the values 0x7FFFFFFD and 0x7FFFFFFE stay past
    // every other
    const Reference& reference = *endpoint.reference;
    const u32 axis = endpoint.flags >> endpointFlag::kAxisShift;
    f32 coordinate = endpoint.isMax() ? reference.max_[axis] : reference.min_[axis];

    if ((endpoint.flags & endpointFlag::kLowMask & endpointFlag::kOffset) != 0) {
        const Gear::Vec3 position = reference.anchor_->position();
        const f32 positionOnAxis = axis == 0 ? position.x : (axis == 1 ? position.y : position.z);
        coordinate = coordinate + positionOnAxis;
    }

    const f32 scaled = coordinate * kValueScale;
    endpoint.value = truncateToInt(scaled);
    if (endpoint.value == INT32_MAX) {
        endpoint.value = endpoint.value - 1;
    } else if (endpoint.value == INT32_MIN) {
        endpoint.value = endpoint.value + 1;
    }
}

void Axis::endpointsAdd(Reference& reference) {
    // 0xBB6580: the reference's low end and high end at the end of the list, flagged with their axis; the reference
    // keeps their places
    const u32 count = manager_.endpointCount_;
    if (count + 2 > endpoints_.size()) endpoints_.resize(count + 2);  // [I] the exe writes past its list here

    Endpoint& low = endpoints_[count];
    low.flags = (index_ << endpointFlag::kAxisShift) | endpointFlag::kMin;
    low.reference = &reference;
    low.value = kNewMinValue;
    reference.places_[index_].min = i32(count);

    Endpoint& high = endpoints_[count + 1];
    high.flags = (index_ << endpointFlag::kAxisShift) | endpointFlag::kMax;
    high.reference = &reference;
    high.value = kNewMaxValue;
    reference.places_[index_].max = i32(count + 1);
}

void Axis::endpointsRemove(Reference& reference) {
    // 0xBB68A0: the low end taken out and everything after it moved down one place, then the high end; each endpoint
    // that moved tells its reference its new place
    const auto close = [&](u32 index, u32 last) {
        // `last` is the place of the list's last endpoint before this one goes
        if (index == last) return;

        std::copy(endpoints_.begin() + index + 1, endpoints_.begin() + last + 1, endpoints_.begin() + index);
        for (u32 moved = index; moved < last; moved++) {
            const Endpoint& endpoint = endpoints_[moved];
            Reference::Places& places = endpoint.reference->places_[index_];
            if ((endpoint.flags & endpointFlag::kMin) == 0) {
                places.max = places.max - 1;
            } else {
                places.min = places.min - 1;
            }
        }
    };

    const u32 count = manager_.endpointCount_;
    close(u32(reference.places_[index_].min), count - 1);
    close(u32(reference.places_[index_].max), count - 2);
}

void Axis::update(Reference& reference) {
    // 0xB85DA0: the low end takes its value and goes down the list when it is below its neighbour; the high end the
    // same and goes down or up; the low end goes up when its neighbour is below it (unless it just went down)
    bool lowWentDown = false;
    const u32 count = manager_.endpointCount_;

    u32 low = u32(reference.places_[index_].min);
    valueMake(endpoints_[low]);
    if (low != 0 && endpoints_[low].value < endpoints_[low - 1].value) {
        bubbleDown(low);
        lowWentDown = true;
    }

    u32 high = u32(reference.places_[index_].max);
    valueMake(endpoints_[high]);
    const bool hasNext = high != count - 1;
    if (high != 0 && endpoints_[high].value < endpoints_[high - 1].value) {
        bubbleDown(high);
    } else if (hasNext && endpoints_[high + 1].value < endpoints_[high].value) {
        bubbleUp(high);
    }

    if (!lowWentDown) {
        low = u32(reference.places_[index_].min);
        if (endpoints_[low + 1].value < endpoints_[low].value) bubbleUp(low);
    }
}

void Axis::bubbleDown(u32 index) {
    // 0xB85B80: while the endpoint is not first and its value is below its lower neighbour's, they swap; the place
    // moves down one whether or not they did (the exe's loop)
    u32 place = index;
    while (place != 0 && endpoints_[place].value < endpoints_[place - 1].value) {
        swap(place - 1);
        place = place - 1;
    }
}

void Axis::bubbleUp(u32 index) {
    // 0xB85C00: the same upward: while the endpoint is not last and the one above it is below its value
    const u32 last = manager_.endpointCount_ - 1;
    u32 place = index;
    while (place != last && endpoints_[place + 1].value < endpoints_[place].value) {
        swap(place);
        place = place + 1;
    }
}

void Axis::swap(u32 index) {
    // 0xB850E0: the endpoints at `index` (lower) and `index + 1` change places. Two ends of one reference stay put.
    // A high end that comes after a low end and moves before it (the boxes begin to overlap on this axis) sets the
    // pair's bit; when the pair then has all axes it is made, the lower reference first in the other's list. A low
    // end that moves before a high end (they stop overlapping) clears the bit, and the pair, if it was one, is
    // taken out of both lists.
    Endpoint& lower = endpoints_[index];
    Endpoint& upper = endpoints_[index + 1];
    Reference& lowerReference = *lower.reference;
    Reference& upperReference = *upper.reference;
    const bool lowerIsMax = lower.isMax();
    const bool upperIsMax = upper.isMax();

    if (lowerReference.slot_ == upperReference.slot_) return;

    const std::array<bool, 3> thisAxis{index_ == 0, index_ == 1, index_ == 2};
    if (!upperIsMax && lowerIsMax) {
        const auto counts = manager_.pairBitsUpdate(lowerReference.slot_, upperReference.slot_, true, thisAxis);
        if (counts.after == manager_.axisCount_) {
            lowerReference.pairs_.push_back(&upperReference);
            upperReference.pairs_.push_back(&lowerReference);
        }
    } else if (upperIsMax && !lowerIsMax) {
        const auto counts = manager_.pairBitsUpdate(lowerReference.slot_, upperReference.slot_, false, thisAxis);
        if (counts.before == manager_.axisCount_) {
            Manager::pairRemove(lowerReference.pairs_, &upperReference);
            Manager::pairRemove(upperReference.pairs_, &lowerReference);
        }
    }

    Reference::Places& lowerPlaces = lowerReference.places_[index_];
    Reference::Places& upperPlaces = upperReference.places_[index_];
    (lowerIsMax ? lowerPlaces.max : lowerPlaces.min) += 1;
    (upperIsMax ? upperPlaces.max : upperPlaces.min) -= 1;
    std::swap(lower, upper);
}

void Axis::offsetSet(Reference& reference, bool offset) {
    // 0xB7FC20(8, 0) or (0, 8) on each of the reference's endpoints that exists
    for (const i32 place : {reference.places_[index_].min, reference.places_[index_].max}) {
        if (place < 0) continue;
        u32& flags = endpoints_[size_t(place)].flags;
        flags = offset ? (flags | endpointFlag::kOffset) : (flags & ~endpointFlag::kOffset);
    }
}

}  // namespace LyN::SweepAndPrune
