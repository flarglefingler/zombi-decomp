#pragma once

#include "VR/Controllers.h"
#include "VR/EyeCamera.h"

// Swing: the right hand swinging what it holds (docs/after-finishing/vr.md, The hands). Ours, not the game's.
namespace Host::VR {

class Swing {
public:
    // Once a game frame, everything in the headset's space
    void update(const HandPoses& hands, const Pose& head);

    f32 speed() const { return swinging_ ? speed_ : 0; }  // metres a second of what is held, 0 without a swing
    f32 age() const { return swinging_ ? f32(time_ - began_) : 0; }  // seconds since the motion that became it began

private:
    f64 time_ = 0;   // of the last pose read
    f64 began_ = 0;  // when the motion rose over the speed a swing ends at
    Gear::Vec3 point_;
    f32 speed_ = 0;
    f32 path_ = 0;  // metres since then
    bool known_ = false, moving_ = false, swinging_ = false;
};

}  // namespace Host::VR
