#pragma once

#include "VR/Controllers.h"
#include "VR/EyeCamera.h"

// Toss: the right hand throwing what it holds (docs/after-finishing/vr.md, The hands). Ours, not the game's.
namespace Host::VR {

class Toss {
public:
    // Once a game frame, everything in the headset's space. True in the frame the hand lets go: once the throw slows down
    bool update(const HandPoses& hands, const Pose& head);

    Gear::Vec3 velocity() const { return fastest_; }  // the hand's at the throw's fastest, metres a second

private:
    f64 time_ = 0;  // of the last pose read
    Gear::Vec3 point_, fastest_;
    f32 fastestSpeed_ = 0;
    f32 path_ = 0;  // metres since the motion began
    bool known_ = false, thrown_ = false;
};

}  // namespace Host::VR
