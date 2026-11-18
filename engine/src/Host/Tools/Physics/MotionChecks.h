#pragma once

#include <vector>

#include "Gear/Math/Math.h"

// MotionChecks (header): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   motion_drop.h                 (no class of its own)
//   motion_chain.h                (no class of its own)
//   motion_overlap.h              (no class of its own)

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

namespace Host::Tools {

// Synthetic query checks: discovery order, shape geometry, filters, ignore list and capacity.
int motionOverlapCheck();

// A box query at a non-finite place against a capsule and a box (MPR, 0x91ACF0): deviation 15's guard, which
// tools/check_mpr_non_finite.py runs with and without
int motionNonFiniteCheck();

// 30,000 random finite pairs through MPR (box-capsule and every pair with a hull): its overlaps counted by pair kind;
// run with and without deviation 15's guard, which must not change one answer (ZD_MPR_STATS=1 adds the most steps its
// loops took)
int motionMprSweep();

}  // namespace Host::Tools
