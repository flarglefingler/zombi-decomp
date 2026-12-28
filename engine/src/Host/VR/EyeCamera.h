#pragma once

#include "Render/FrameSubmission.h"

// The eyes' cameras: a headset's eye pose set on the game's camera (docs/after-finishing/vr.md). Ours, not the game's.
namespace Host::VR {

// A place in the headset's space (x right, y up, looking along -z): metres and a unit quaternion
struct Pose {
    Gear::Vec3 position;
    f32 orientation[4] = {0, 0, 0, 1};  // x, y, z, w
};

// An eye as the headset gives it, and the tangents of its field of view's four sides (left and down are negative)
struct EyePose : Pose {
    f32 tanLeft = -1, tanRight = 1, tanUp = 1, tanDown = -1;
};

// The headset's place and heading that stand for the game's camera: the head's when the view starts or is recentred
struct HeadOrigin {
    Gear::Vec3 position;
    f32 yaw = 0;  // radians, around the headset's +y; 0 looks along -z
};

// The game direction the origin looks along
struct ViewHeading {
    f32 yaw = 0;
    f32 pitch = 0;  // the menu camera's; 0 with a player, whose horizon stays level
};

// A direction of the pose's own in the headset's space
Gear::Vec3 turned(const Pose& pose, Gear::Vec3 direction);

HeadOrigin headOriginOf(const EyePose& left, const EyePose& right);

// The head's yaw from the origin's and its pitch (radians, left and up positive)
void headAngles(const EyePose& left, const EyePose& right, const HeadOrigin& origin, f32& yaw, f32& pitch);

// The origin moved for a view turned by `angle`, so that it turns around the head and not around the origin
void turnAroundHead(HeadOrigin& origin, const EyePose& left, const EyePose& right, f32 angle);

// A pose in the game's world, for the game camera's place `at`: a matrix whose axes are right, ahead and up
Gear::Mat4 placeInGame(Gear::Vec3 at, ViewHeading heading, const Pose& pose, const HeadOrigin& origin);

// The game's camera seen from an eye. The game gives the place; the head gives the direction, from the game's `heading`
// that the origin looks along (HeadAim). The game's field of view stays in `gameFovY` and `gameAspect`, so the item view
// distances and the LOD levels are retail's
Render::Camera eyeCamera(const Render::Camera& game, ViewHeading heading, const EyePose& eye, const HeadOrigin& origin);

}  // namespace Host::VR
