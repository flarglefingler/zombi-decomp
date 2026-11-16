#pragma once

#include <vector>

#include "EdgeAnimation/signal.h"
#include "EdgeAnimation/EdgeAnimation.h"
#include "Resource/ResourceContainer.h"

// A track list (.trl, tag TRL_, version 34; loader 0x837100; docs/formats/animation.md 1.4): an
// animation as the ACT plays it, the Edge animation it carries (kept 16-aligned at trl+0x14) with
// its signal lists (trl+0x1C, EdgeAnimation/signal.h).
namespace LyN::EdgeAnimation {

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

}  // namespace LyN::EdgeAnimation
