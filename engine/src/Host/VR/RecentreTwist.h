#pragma once

#include "VR/Controllers.h"
#include "VR/EyeCamera.h"

// RecentreTwist: both controllers turned over, the backs of the hands to each other, asks for the view to be set again
// (docs/after-finishing/vr.md, The height). Ours, not the game's.
namespace Host::VR {

class RecentreTwist {
public:
    // Once a game frame, everything in the headset's space. True once per twist, when it has been held a moment
    bool update(const HandPoses& hands, const Pose& head, f32 dt);

private:
    f32 held_ = 0;  // seconds
    bool made_ = false;
};

}  // namespace Host::VR
