#pragma once

#include <array>
#include <vector>

#include "Gear/Math/Math.h"
#include "Gear/Types.h"

// Reference (header): one body's entry in the sweep-and-prune manager (the exe's SnP reference, 0x84 bytes, made by
// 0xBB6C40 with the constructor 0xB7EDE0; docs/formats/sweep_and_prune.md).
//   - the box it stands for: the current one (+0x14, +0x20) and the last one the manager sorted (+0x50, +0x5C), both
//     in the body's own space, to which the position the reference is linked to (0xB7FCC0) is added;
//   - the two positions it follows, the body's current one (+0x7C, 0xB7FCC0) and its old one (+0x80, 0xB7FC80), read
//     when an endpoint's value is made, not when the link is set (Manager::anchorSet);
//   - its six endpoints' places in the manager's three sorted lists (+0x2C to +0x40);
//   - its pairs: the references it overlaps on all three axes, in the order the sort made them (+0x6C);
//   - its flags (+0x68): queued for the manager's next flush (2), suspended (4), and made with an old position (0x10).
// The body it belongs to and its modifier (+0x00, +0x04) are the owners' own: the manager never reads them.

namespace LyN::SweepAndPrune {

class Manager;

// What a reference follows: the position of the body it stands for now and as of the frame's start (the exe links
// the pointers of the body's current and old transforms; here the body answers when asked).
class Anchor {
public:
    virtual ~Anchor() = default;
    virtual Gear::Vec3 position() const = 0;     // +0x7C: the current transform's position
    virtual Gear::Vec3 oldPosition() const = 0;  // +0x80: the old transform's position (0x633B20)
};

// The flag bits of a reference (+0x68) and of an endpoint (+0x0C)
namespace referenceFlag {
constexpr u32 kInitial = 1;    // set by the constructor (0xB7EDE0), never read
constexpr u32 kQueued = 2;     // in the manager's list of changed boxes (0xB7F990)
constexpr u32 kSuspended = 4;  // in the manager's list of suspended references (0xB7FA90)
constexpr u32 kSweeps = 0x10;  // linked to an old position: its box is swept from it (0xB7FC80, 0xB85430)
}  // namespace referenceFlag

namespace endpointFlag {
constexpr u32 kMin = 1;       // the box's low end (the first of a reference's two, 0xBB6580)
constexpr u32 kMax = 2;       // the box's high end
constexpr u32 kOffset = 8;    // the value adds the reference's position (0xB7FCC0)
constexpr u32 kAxisShift = 30;
constexpr u32 kLowMask = 0x3FFFFFFF;
}  // namespace endpointFlag

// The values an endpoint can start with before the sort sets its own: just past the end of any other (0xBB6580)
constexpr i32 kNewMinValue = 0x7FFFFFFD;
constexpr i32 kNewMaxValue = 0x7FFFFFFE;

class Reference {
public:
    // The reference's index in its manager (+0x78): where the manager keeps it and what its pair bits are made of
    u16 slot() const { return slot_; }
    u32 flags() const { return flags_; }
    const Anchor* anchor() const { return anchor_; }

    // The references this one overlaps, in the order the sort found them (+0x6C, +0x70)
    const std::vector<Reference*>& pairs() const { return pairs_; }

    // 0xB7FB60: the box (nine floats, the first three unused here) with the exe's 0.01 added to each side. The
    // reference is not queued by it: the owner queues it (Manager::queueSet).
    void boxSet(const f32* nineFloats);

    // The owners' own, never read by the manager
    void* owner = nullptr;     // +0x00: the body
    void* modifier = nullptr;  // +0x04: its modifier

private:
    friend class Manager;
    friend class Axis;

    // The endpoints' places in each axis' list, -1 for none (+0x2C: min x, +0x30: max x, +0x34, +0x38, +0x3C, +0x40)
    struct Places {
        i32 min = -1;
        i32 max = -1;
    };

    // +0x08 (three floats), +0x14 / +0x20 (min and max), +0x44, +0x50 / +0x5C: B770C0's initial values
    std::array<f32, 3> unused_{0, 0, 0};
    std::array<f32, 3> min_{-1, -1, -1};
    std::array<f32, 3> max_{1, 1, 1};
    std::array<f32, 3> sortedMin_{-1, -1, -1};
    std::array<f32, 3> sortedMax_{1, 1, 1};
    std::array<Places, 3> places_;
    u32 flags_ = referenceFlag::kInitial;
    std::vector<Reference*> pairs_;
    u16 slot_ = 0;
    const Anchor* anchor_ = nullptr;
};

}  // namespace LyN::SweepAndPrune
