#pragma once

#include <vector>

#include "core/math.h"
#include "reflx/reflection.h"

struct zd_MTH_tt_Curve;

namespace rabbids {

// The reflected 28-byte rumble descriptor passed to RumbleManager::queue (0x102BE6B0).
struct PadRumbleDescriptor {
    i32 priority = 0;
    i32 mode = 0;  // 0: curve, 1: fixed force and duration
    zd_MTH_tt_Curve* curve = nullptr;
    f32 force = 0;
    f32 duration = 0;

    static PadRumbleDescriptor read(const reflx::View& owner, const char* field);
};

// The campaign's rumble manager (+0x90 of the AI manager). It selects the highest priority live
// descriptor, dispatches fixed events once and curve events every update (0x102BE600/720/750/330).
class PadRumble {
public:
    static void queue(const PadRumbleDescriptor& descriptor);
    static void update(f32 dt);
    static void reset();

private:
    struct Event {
        PadRumbleDescriptor descriptor;
        f32 elapsed = 0;
        u64 id = 0;
    };
    std::vector<Event> events_;
    u64 current_ = 0;
    u64 next_ = 1;
    static PadRumble& instance();
};

}  // namespace rabbids
