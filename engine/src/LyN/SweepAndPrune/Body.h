#pragma once

#include "SweepAndPrune/Reference.h"

// Body (header): what owns a sweep-and-prune reference: a collision object's modifier (class 0x14, 0x6B9830) or a
// DYN's (class 0x15, 0x74DA40). In the exe the modifier holds the reference at +0x2C and answers the world's box
// update at vtable +0x64 (0x6B9C60, 0x74DFC0); the manager (Manager.h) makes and frees the reference for it, the
// world's list of changed objects (0x60CE30, 0x60FF40) calls the update. A body is also the reference's anchor:
// where its object is now and was at the frame's start.

namespace LyN::SweepAndPrune {

class Manager;

// The class of the modifier that owns a reference (+0x10 of the modifier: what 0x7B8F60 tests of a pair's)
constexpr u32 kModifierCollisionObject = 0x14;
constexpr u32 kModifierDyn = 0x15;

class Body : public Anchor {
public:
    // 0x6B9C60 / 0x74DFC0 (vt+0x64): the box taken again from the object where it is now, set on the reference and
    // queued (Manager::boxSet)
    virtual void boxUpdate() = 0;

    // The modifier's class: kModifierCollisionObject or kModifierDyn
    virtual u32 modifierType() const = 0;

    // The modifier's +0x2C: the reference, null when the body has none (not applied, or suspended)
    Reference* reference = nullptr;

    // The manager that made the reference (null with it)
    Manager* manager = nullptr;

    // The object's flag 0x80 of the world's list of changed objects (0x60CE30): the body waits there for the next
    // box update
    bool changed = false;
};

}  // namespace LyN::SweepAndPrune
