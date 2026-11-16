#pragma once

#include "Gear/Math/Math.h"
#include "EdgeAnimation/EdgeAnimation.h"
#include "EdgeAnimation/EdgeSkeleton.h"

// The magic box (root motion; docs/formats/animation.md 3.7): the skeleton's joint 0, MagicBox,
// sampled alone from an anim's Edge animation. Every node keeps the magic box's move of its last
// goForward at +0x50, a row-vector matrix (rows X, Y, Z, T: core::Mat4's storage): an anim the
// move from its previous sample to its new one, an item or an action its children's composed, a
// mix and a blend theirs interpolated. The arithmetic the nodes share is here, in the exe's
// operation order (built with -ffp-contract=off).
namespace LyN::Actions {

// 0x6E3AA0 -> 0x6E2C40: the joint's matrix in the animation at `time` (the single-joint evaluate,
// its quaternion normalised with rsqrt and a Newton step, its rows scaled; T the translation). [I]
// The sample's copy into the skeleton's local 0 is left out: the job's locals overwrite it.
Gear::Mat4 magicBoxSample(const LyN::EdgeAnimation::Animation& animation, const LyN::EdgeAnimation::Skeleton& skeleton,
                          f32 time, u32 joint = 0);

// 0x7818B0's arithmetic: the new sample times the previous one's rigid inverse (its 3x3 transposed,
// T' = −T through it), the product 0xB6AD40: the move expressed in the previous sample's frame.
Gear::Mat4 magicBoxDelta(const Gear::Mat4& previous, const Gear::Mat4& now);

// The item's and action's compose (0x77CE10, 0x77B310): acc's 3x3 times the child's (0x4B0D20), the
// translations summed, not rotated.
void magicBoxCompose(Gear::Mat4& acc, const Gear::Mat4& child);

}  // namespace LyN::Actions
