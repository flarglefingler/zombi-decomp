#include "Tools/Nav/nav_nmob_check.h"

#include <cstdio>

#include "NavigationModifier/Nmob/delayed_placement.h"

namespace Host::Tools {

int nmobCheck() {
    LyN::NavigationModifier::Nmob tuning;
    tuning.minimumDelayToCheck = 0.125f;
    tuning.maxAllowedError = 0.5f;
    tuning.minimumDelayToApply = 1;
    LyN::NavigationModifier::DelayedPlacement state;
    Gear::Mat4 frame;
    state.reset(frame);
    auto expect = [&](f32 time, bool wanted) {
        const bool actual = state.take(frame, time, tuning);
        if (actual != wanted) std::fprintf(stderr, "NMOB at %.3f: placement %d, expected %d\n", time, actual, wanted);
        return actual == wanted;
    };

    frame.at(0, 3) = 1;
    if (!expect(0.125f, false)) return 1;
    frame.at(0, 3) = 0.5f;
    if (!expect(0.25f, false) || !expect(1, false) || !expect(1.25f, true)) return 1;
    std::puts("ok  NMOB check/time/error thresholds are strict; small moves wait for exact placement");

    frame.at(0, 3) = 1.5f;
    if (!expect(1.375f, false) || !expect(1.5f, true)) return 1;
    if (state.frame().at(0, 3) != 1.5f) return 1;
    std::puts("ok  NMOB error above the threshold publishes the new frame on the next eligible check");

    if (!expect(2.75f, false)) return 1;
    frame.at(0, 3) = 1.75f;
    if (!expect(3, false) || !expect(4, true)) return 1;
    std::puts("ok  an unchanged exact-position check still advances its clock");

    frame.at(0, 0) = -1;
    if (!expect(4.25f, true)) return 1;
    state.reset(frame);
    frame.at(2, 3) = 2;
    if (!expect(0.125f, false) || !expect(0.25f, true)) return 1;
    std::puts("ok  NMOB checks basis changes too; reinit resets both clocks");

    return 0;
}

}  // namespace Host::Tools
