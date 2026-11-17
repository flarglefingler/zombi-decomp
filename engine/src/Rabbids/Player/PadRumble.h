#pragma once

#include <vector>

#include "Gear/Math/Math.h"
#include "Rabbids/Reflection/Reflection.h"

struct MathCurve;

namespace Rabbids {

// The reflected 28-byte rumble descriptor passed to RumbleManager::queue (0x102BE6B0): +0 the
// priority, +4 the mode, +8 the curve, (+0xC), +0x10 the force, +0x14 the duration, +0x18 the time
// elapsed (0 when queued).
struct PadRumbleDescriptor {
    i32 priority = 0;
    i32 mode = 0;  // 1: a fixed force for its duration; otherwise the curve's value for 0.1 s
    MathCurve* curve = nullptr;
    f32 force = 0;
    f32 duration = 0;

    static PadRumbleDescriptor read(const reflx::View& owner, const char* field);
};

// The campaign's rumble manager (+0x90 of the AI manager, whose init resets it and whose update runs it
// after the music manager's): its queued descriptors (+0x30, a vector:
// +0x34 data, +0x38 count) and the index of the current one (+0x40, −1 none). Each update picks a
// descriptor by its place in the queue and its priority against the current one's, sends it, and
// expires the ended ones (0x102BE720: 0x102BE600, 0x102BE750, 0x102BE330). docs/player.md, The pad.
class PadRumble {
public:
    // 0x102BE6B0
    static void queue(const PadRumbleDescriptor& descriptor);

    // 0x102BE720
    static void update(f32 dt);

    // 0x102BE470: the queue emptied, no current descriptor
    static void reset();

private:
    struct Event {
        PadRumbleDescriptor descriptor;
        f32 elapsed = 0;  // +0x18
    };

    std::vector<Event> events_;  // +0x30
    i32 current_ = -1;           // +0x40: an index into events_
    static PadRumble& instance();
    static void send(const Event& event);  // 0x102BE490 (mode 1) / 0x102BE560 (the others)
};

}  // namespace Rabbids
