#pragma once

#include "Gear/Types.h"

// EyeResolution: how large the 3D view is drawn in an eye's image, so that the GPU keeps up with the headset
// (docs/after-finishing/vr.md, The picture). Ours, not the game's.
namespace Host::VR {

class EyeResolution {
public:
    // Once a frame: the GPU's time for one and the headset's time between two, in seconds
    void update(f32 gpu, f32 period);

    f32 scale() const;  // of the image's width and height
    void restart() { frames_ = 0; }  // the times before are another picture's (a load, a menu)

private:
    int step_ = 1;
    int frames_ = 0;    // counted into the mean
    f32 mean_ = 0;      // seconds
    f32 light_ = 0;     // seconds the next larger size would have fitted
};

}  // namespace Host::VR
