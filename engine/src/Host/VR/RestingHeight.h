#pragma once

#include "Gear/Types.h"

// RestingHeight: the head's height that stands for the game's eyes (docs/after-finishing/vr.md, The height). Ours, not the
// game's. It follows the player's posture, sitting or standing, and leaves out a short crouch or a lean.
namespace Host::VR {

class RestingHeight {
public:
    void reset(f32 height);

    // Once a frame, with the head's height in metres; the resting one
    f32 update(f32 height, f32 dt);

private:
    f32 resting_ = 0;
    f32 level_ = 0;    // where the head has stayed
    f32 stayed_ = 0;   // seconds
    bool moving_ = false;  // the resting height is on its way to the level
};

}  // namespace Host::VR
