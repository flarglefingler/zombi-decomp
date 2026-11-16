#pragma once

#include <vector>

#include "Gear/Core/Types.h"

// An overlap record (vtable 0xCB26CC, 0x48 bytes, made by 0x88B160, pooled by 0x88BE80; docs/
// formats/motion_library.md 8.5): the narrowphase's note that a pair with a zone (a phantom body)
// overlaps, kept instead of a contact record. Its bodies (+8, +0xC) and their serials (+0x10,
// +0x14), the shape pairs that overlap (+0x30 data, +0x34 count; each i | j << 16, A's entry and
// B's), its state (+0x3C) and whether this step's run touched it (+0x40). Both bodies keep it in
// their overlap ring (+0x64, the ring of type 0: the record's +0x18 / +0x1C next and previous in
// A's, +0x20 / +0x24 in B's).
namespace LyN::MotionLibrary {

class Body;

struct OverlapRecord {
    // +0x3C: 0 the bodies began to overlap this step, 1 they still do, 2 they've parted (the record
    // is freed at the next run's start)
    enum State : u32 { kEntered = 0, kStaying = 1, kLeft = 2 };

    Body* bodyA = nullptr;  // +8
    Body* bodyB = nullptr;  // +0xC
    u32 serialA = 0, serialB = 0;  // +0x10, +0x14
    std::vector<u32> pairs;  // +0x30 / +0x34
    u32 state = kEntered;     // +0x3C (the constructor's −1, set at once by 0x88DF90)
    bool touched = false;    // +0x40

    // The shape pair's index in the list, or −1
    i32 find(u16 a, u16 b) const;

    // The pair taken out by moving the last one into its place (count−1, pairs[i] = pairs[count])
    void removeAt(u32 i);
};

// 0x903250(0): the record into both bodies' overlap rings. A ring's head is the body's +0x64; a
// record joins an empty ring as its head, else right after the head. As a list from the head:
// [head, newest, ..., oldest]
void linkOverlap(OverlapRecord& r);

// 0x903310(0): out of both rings; a body whose head it was gets the record before it (in the list,
// the last one moves to the front)
void unlinkOverlap(OverlapRecord& r);

}  // namespace LyN::MotionLibrary
