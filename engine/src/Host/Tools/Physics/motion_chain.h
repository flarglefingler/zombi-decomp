#pragma once

#include <vector>

#include "Gear/Math/Math.h"

namespace LyN::BigFile {
class Library;
}
namespace LyN::K3D {
struct SceneMotionObject;
}

// zd_physics --motion-chain [powered] (tools only; docs/formats/motion.md 11, package 3's check):
// the level's MOTION components made as entities in world 0, then the zombie ragdoll
// (`ragdollKey`, Fixed_Part_skeleton.mtn) as a level component: its 11 bodies and 10 joints. Its
// bind pose is rebuilt from the joints' frames ([I] tools only, docs/deviations.md T55 (6): each
// attached body turned so its joint's axes meet the base's, moved so the anchors meet), from the
// hips with no rotation, the lowest body 1 m above `drop`. Limp: every body in mode 0, let fall. Powered: the hips held in
// mode 1, the limbs in mode 2, their motors' targets the bind pose's relative rotations. Each
// frame (two library steps of dt/2) a line: the hips' height, the bodies asleep, the widest gap
// between a joint's anchors and the worst limit overrun; every 20 frames each body's place; at the
// end each joint's angles against its limits.
namespace Host::Tools {

void motionChain(const LyN::BigFile::Library& library, const std::vector<LyN::K3D::SceneMotionObject>& objects,
                 u32 ragdollKey, Gear::Vec3 drop, int frames, f32 dt, bool powered);

}  // namespace Host::Tools
