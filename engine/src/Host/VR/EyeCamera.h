#pragma once

#include "Render/FrameSubmission.h"

// The eyes' cameras: a headset's eye pose set on the game's camera (docs/after-finishing/vr.md). Ours, not the game's.
namespace Host::VR {

// An eye as the headset gives it: metres and a unit quaternion in the headset's space (x right, y up, looking along -z),
// and the tangents of its field of view's four sides (left and down are negative)
struct EyePose {
    Gear::Vec3 position;
    f32 orientation[4] = {0, 0, 0, 1};  // x, y, z, w
    f32 tanLeft = -1, tanRight = 1, tanUp = 1, tanDown = -1;
};

// The headset's place and heading that stand for the game's camera: the head's when the view starts or is recentred
struct HeadOrigin {
    Gear::Vec3 position;
    f32 yaw = 0;  // radians, around the headset's +y; 0 looks along -z
};

HeadOrigin headOriginOf(const EyePose& left, const EyePose& right);

// The game's camera seen from an eye. The game gives the place and the heading; the head gives the rest (the game's own
// pitch and roll are left out: the horizon stays level). The game's field of view stays in `gameFovY` and `gameAspect`, so
// the item view distances and the LOD levels are retail's
Render::Camera eyeCamera(const Render::Camera& game, const EyePose& eye, const HeadOrigin& origin);

}  // namespace Host::VR
