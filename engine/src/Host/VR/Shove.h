#pragma once

#include "VR/Controllers.h"
#include "VR/EyeCamera.h"

// Shove: both hands pushed out ahead of the player at once (docs/after-finishing/vr.md, The hands). Ours, not the game's.
namespace Host::VR {

class Shove {
public:
    // Once a game frame, everything in the headset's space. True in the frame a shove is made
    bool update(const HandPoses& hands, const Pose& head, f32 dt);

private:
    f32 reach_[HandPoses::kHandCount] = {};  // metres ahead of the head
    f32 speed_[HandPoses::kHandCount] = {};  // metres a second, smoothed
    bool known_ = false;                     // reach_ is the last frame's
    bool armed_ = true;                      // the hands have stopped since the last one
};

}  // namespace Host::VR
