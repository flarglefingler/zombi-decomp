#pragma once

#include <vector>

#include "SweepAndPrune/Reference.h"

// Axis (header): one of the manager's three sorted lists of endpoints (the exe's axis object, 0xC bytes, made by
// 0xB7EF30: its array of 0x10-byte endpoints at +0, the manager at +4, the axis number at +8). Every reference has
// two endpoints in each list, the low and the high end of its box on that axis; the list is kept sorted by the
// endpoints' values (the box's coordinate, with the body's position added, times 100, as an integer), and a swap of
// two neighbours is what makes and ends a pair (0xB850E0). Private to the module: only the manager uses it.

namespace LyN::SweepAndPrune {

class Manager;

// An endpoint (0x10 bytes): the reference, the value, the pointer to the coordinate (here made from the flags) and
// the flags (+0x0C: bit 0 low end, bit 1 high end, bit 3 position added, bits 30 and 31 the axis)
struct Endpoint {
    Reference* reference = nullptr;
    i32 value = 0;
    u32 flags = 0;

    bool isMax() const { return (flags & endpointFlag::kMin) == 0; }
};

class Axis {
public:
    Axis(Manager& manager, u32 index, u32 capacity) : manager_(manager), index_(index), endpoints_(capacity) {}

    const std::vector<Endpoint>& endpoints() const { return endpoints_; }

    // 0xBB6580: the reference's two endpoints at the end of the list, with the values that put them past everything
    void endpointsAdd(Reference& reference);

    // 0xBB68A0: the reference's two endpoints taken out, the others closing up
    void endpointsRemove(Reference& reference);

    // 0xB85DA0: the reference's endpoints take their values (0xB85F10) and sort into place
    void update(Reference& reference);

    // 0xB7FC20 over the reference's endpoints (0xB7FCC0): the position added or not
    void offsetSet(Reference& reference, bool offset);

private:
    // 0xB85F10: the endpoint's value
    void valueMake(Endpoint& endpoint) const;

    // 0xB85B80, 0xB85C00: the endpoint at `index` moves down or up the list while its value is out of order
    void bubbleDown(u32 index);
    void bubbleUp(u32 index);

    // 0xB850E0: the endpoints at `index` and `index + 1` change places; when that starts or ends an overlap on all
    // axes, the two references' pairs follow
    void swap(u32 index);

    Manager& manager_;
    u32 index_;
    std::vector<Endpoint> endpoints_;
};

}  // namespace LyN::SweepAndPrune
