#pragma once

#include <memory>
#include <unordered_map>

#include "Gear/Math/Math.h"
#include "Events/Tracks/Track.h"

// AnimationTrack, the type-17 track: plays an animation (a track list) on the bound object's skeleton, with the
// blend from the previous cue's animation, the sounds of its signals and the magic box's root motion.
// Was: TracksAnimation.h / TracksAnimation.cpp (this file only keeps its name; nothing was folded into it).
// Specs: docs/formats/animation.md, docs/formats/video.md.

namespace LyN::EdgeAnimation {
class AnimationTrackList;
class Skeleton;
struct Signal;
}  // namespace LyN::EdgeAnimation

namespace LyN::Objects {
class GameObject;
}

// Type 17, an animation (vt+0x38 0x841F30): the cue's track list played on the bound object's
// skeleton from its start frame at its rate, blended from the previous cue's over its blend frames
// (0x841C70), with the sounds its type-1 signals play (0x84BDA0). A cue whose spec flags (the first
// two bytes of its payload, the cue record's +8) have bit 4 also moves the bound object by the
// animation's magic box: each frame's move from the last frame's pose to this one's, in the
// object's frame, applied to its matrix (the zombies of the evacuation's film walk by it).
namespace LyN::Events {

class AnimationTrack final : public EventTrack {
public:
    void apply(EventModifier& event, size_t track, size_t cue, f32 fraction) override;
    void stop(EventModifier& event) override;

private:
    void stopSounds(EventModifier& event);
    void rootMotionApply(EventModifier& event, size_t track, LyN::Objects::GameObject& target,
                         const LyN::EdgeAnimation::AnimationTrackList& list,
                         const LyN::EdgeAnimation::Skeleton& skeleton, f32 baseTime, f32 poseTime,
                         const Gear::Mat4& poseMagicBox);

    u32 key_ = 0;
    std::shared_ptr<const LyN::EdgeAnimation::AnimationTrackList> list_;
    u32 previousKey_ = 0;
    std::shared_ptr<const LyN::EdgeAnimation::AnimationTrackList> previousList_;
    f32 time_ = 0;

    // The magic box (joint 0) of the last pose, which the exe keeps in the skeleton's local 0 between
    // frames, and the animation player's time (0x841F30's local_8 +0x14): the root motion's base
    Gear::Mat4 magicBox_;
    bool haveMagicBox_ = false;
    f32 playerTime_ = 0;
    std::unordered_map<const LyN::EdgeAnimation::Signal*, u32> sounds_;
};

}  // namespace LyN::Events
