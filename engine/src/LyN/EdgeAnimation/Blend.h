#pragma once

#include <array>
#include <span>
#include <vector>

#include "Gear/Core/Types.h"
#include "EdgeAnimation/EdgeAnimation.h"
#include "EdgeAnimation/EdgeSkeleton.h"

// The animation job (docs/formats/animation.md 2.2 and 2.3): a blend tree, given as the lists of
// branches and leaves an ACT tree generates, turned into a command list (0xC34F70 -> 0xC34E40),
// run on a stack of poses (0xC34750: evaluate a leaf, blend the top two), and the top pose turned
// into joint matrices (0xC2E3A0). A leaf whose animation carries per-joint weights makes a weighted
// pose, which the blends combine and the joint matrices apply (towards the skeleton's bind pose).
namespace LyN::EdgeAnimation {

// A child reference in a branch: 0x8000 | leaf index, or 0x4000 | branch index; 0 is none.
constexpr u16 kLeaf = 0x8000, kBranch = 0x4000;

// A leaf (16 bytes in the exe, 0x781D20): the animation, its header size, flags (0 from the ACT;
// 0x6 a stored pose is copied instead, 0x1 a command 4 follows: neither implemented, and nothing
// builds them: docs/formats/census.md) and the time.
struct Leaf {
    const Animation* animation = nullptr;
    u16 headerSize = 0;
    u16 flags = 0;
    f32 time = 0;
};

// A branch (16 bytes): the operation (0, a linear blend, is the only one the ACT builds, the blend
// node's too, 0x780920; 1..6, the relative blends, aren't implemented and nothing builds them:
// docs/formats/census.md), its left and right children, flags and α.
struct Branch {
    u16 operation = 0;
    u16 left = 0, right = 0;
    u16 flags = 0;
    f32 alpha = 0;
};

// A joint's matrix as the game stores it: rows X, Y, Z (the axes with the scale) and T (the
// translation, w 1), row vectors; the same 16 floats as core::Mat4's storage.
using Matrix = std::array<f32, 16>;

// 0xC2E3A0: evaluates the tree from its root (branch 0 when there are branches, else leaf 0) on
// the skeleton and writes each joint's local matrix and its matrix in the owner's space
// (local × the parent's, parents[j] < 0 for a root), in the skeleton's joint order.
void evaluate(std::span<const Branch> branches, std::span<const Leaf> leaves, const Skeleton& skeleton,
              std::span<const i32> parents, std::vector<Matrix>& local, std::vector<Matrix>& owner);

}  // namespace LyN::EdgeAnimation
