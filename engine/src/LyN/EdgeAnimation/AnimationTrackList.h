#pragma once

#include <vector>
#include <array>
#include <span>

#include "EdgeAnimation/EdgeAnimation.h"
#include "Resource/ResourceContainer.h"
#include "Gear/Types.h"

// The track list (.trl) and the animation job built on the Edge animation, as three parts in this order:
//   Signal, SignalList   the moments of an animation that the anim player gathers (0x797730 and 0x7977E0)
//   AnimationTrackList   the .trl: its flags, its signal lists and the Edge animation it carries (loader 0x837100)
//   Leaf, Branch, Matrix, evaluate   the animation job: a blend tree turned into commands, run on a stack of poses
//                                    (0xC34750) and turned into joint matrices (0xC2E3A0)
// Was: signal.h (Signal, SignalList), track_list.h (AnimationTrackList), Blend.h (Leaf, Branch, Matrix, evaluate).
// Specified by docs/formats/animation.md 1.4, 2.2, 2.3 and 3.6.

namespace LyN::EdgeAnimation {

// A track list's signals (the .trl's signal block, 0x797730; docs/formats/animation.md 1.4 and
// 3.6): moments of the animation, in lists by id (2000 sounds, 1002 footsteps, 6000...), that
// the anim player gathers as it crosses them (Actions/ActionSignals.h) and the gamecode reads through
// the ACT_CurSignal* natives.
// A signal (0x835A80): its time and length (s), its flags (m_flags: 2 stop-on-out, 0xCB0534),
// and its data: type 0 an id (0x84BD70), type 1 a sound (0x84BDE0).
struct Signal {
    f32 time = 0;       // m_time
    f32 length = 0;     // m_length
    u32 flags = 0;      // m_flags
    u32 type = 0;       // 0 an id, 1 a sound
    u32 id = 0;         // type 0: m_id; type 1: m_mdfRank (the natives read both at the same place)
    u32 soundBank = 0;  // type 1: m_soundBank, the kit's bank index
    u32 soundId = 0;    // type 1: m_soundId, the bank's item
    u32 channel = 0;    // type 1: m_channel
};

// A list of signals (0x7977E0): m_id, the list the natives take, and its signals in file order.
struct SignalList {
    u32 id = 0;
    std::vector<Signal> signals;
};

// A track list (.trl, tag TRL_, version 34; loader 0x837100; docs/formats/animation.md 1.4): an
// animation as the ACT plays it, the Edge animation it carries (kept 16-aligned at trl+0x14) with
// its signal lists (trl+0x1C, EdgeAnimation/AnimationTrackList.h).
class AnimationTrackList {
public:
    // Throws core::LoadError, also for the versions below 0x21 that carry event tracks.
    static AnimationTrackList load(const LyN::Resource::Resource& resource);

    u32 flags() const { return flags_; }             // trl+0x04, m_Flags (0x2: signals follow)
    f32 frameDelay() const { return frameDelay_; }   // trl+0x08, m_FrameDelay (1/30)
    f32 duration() const { return animation_.duration(); }  // trl+0x0C, the animation's +4
    f32 speed() const { return speed_; }             // trl+0x10, m_speed: the root's average speed

    // trl+0x14: the Edge animation; a track list without one (size 0) has none, and its leaves
    // aren't generated (0x781D20)
    bool hasAnimation() const { return hasAnimation_; }
    const LyN::EdgeAnimation::Animation& animation() const { return animation_; }

    // trl+0x1C: the signal lists, when m_Flags has 0x2 (0x797730)
    const std::vector<SignalList>& signalLists() const { return signalLists_; }

private:
    u32 flags_ = 0;
    f32 frameDelay_ = 0;
    f32 speed_ = 0;
    bool hasAnimation_ = false;
    LyN::EdgeAnimation::Animation animation_;
    std::vector<SignalList> signalLists_;
};

// The animation job (docs/formats/animation.md 2.2 and 2.3): a blend tree, given as the lists of
// branches and leaves an ACT tree generates, turned into a command list (0xC34F70 -> 0xC34E40),
// run on a stack of poses (0xC34750: evaluate a leaf, blend the top two), and the top pose turned
// into joint matrices (0xC2E3A0). A leaf whose animation carries per-joint weights makes a weighted
// pose, which the blends combine and the joint matrices apply (towards the skeleton's bind pose).
// A child reference in a branch: 0x8000 | leaf index, or 0x4000 | branch index; 0 is none.
constexpr u16 kLeaf = 0x8000;    // a child that is a leaf
constexpr u16 kBranch = 0x4000;  // a child that is a branch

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
