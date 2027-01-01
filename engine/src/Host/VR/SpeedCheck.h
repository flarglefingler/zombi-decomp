#pragma once

#include "VR/Controllers.h"

// SpeedCheck: whether the speeds the headset's runtime gives for the grips are those of its own poses
// (docs/after-finishing/vr.md, The hands). Ours, not the game's.
namespace Host::VR {

class SpeedCheck {
public:
    // Once a game frame. A hand whose speeds are not its motion's is left without them (`moving`)
    void update(HandPoses& hands);

private:
    // Of late, by the runtime's speeds and by its poses, in metres and in radians
    struct Way {
        f32 told = 0, gone = 0;

        void add(f32 toldNow, f32 goneNow, f32 kept);
        bool wrong(f32 slack) const;
    };

    struct Hand {
        bool known = false, wrong = false;
        Pose grip;
        Way moved, turned;
    } hands_[HandPoses::kHandCount];
    f64 time_ = 0;
    bool reported_ = false;
};

}  // namespace Host::VR
