#pragma once

#include <vector>

#include "Gear/Math/Math.h"

namespace LyN::BigFile {
class Library;
}
namespace LyN::K3D {
struct SceneMotionObject;
}

// zd_physics --motion-drop (tools only; docs/formats/motion.md 11, package 2's check): the level's
// MOTION components made as entities in world 0, then the zombie ragdoll's hips (a 0.16 m sphere)
// and a thigh (a capsule) from `ragdollKey` (Fixed_Part_skeleton.mtn), made physical (group 4) and
// dropped side by side from 1 m above `drop` (1 m apart along x); each library step (dt/2) one
// line: each body's height, its vertical velocity, its sleep state and its contact points, until
// both sleep (or `frames` frames).
namespace Host::Tools {

void motionDrop(const LyN::BigFile::Library& library, const std::vector<LyN::K3D::SceneMotionObject>& objects,
                u32 ragdollKey, Gear::Vec3 drop, int frames, f32 dt);

}  // namespace Host::Tools
