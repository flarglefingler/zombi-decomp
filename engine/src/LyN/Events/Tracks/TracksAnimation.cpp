#include "Events/Tracks/TracksAnimation.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

#include "Actions/MagicBox.h"
#include "EdgeAnimation/track_list.h"
#include "Gear/Logging/Log.h"
#include "EdgeAnimation/Blend.h"
#include "Events/EventModifier.h"
#include "Math/matrix.h"
#include "Math/quaternion.h"
#include "Objects/GameObject.h"
#include "Skeleton/SkeletonModifier.h"
#include "Sound/SLib/System/SLibSystem.h"
#include "Sound/SnkKitModifier.h"
#include "World/Objects.h"
#include "Gear/Logging/Trace.h"

// The animation track (type 17, 0x841F30): the cue's track list played on the bound object's skeleton, blended from
// the previous cue's list over the cue's blend frames, with the sounds its signals start and, when the cue asks for
// it, the magic box's root motion moved onto the object. Two file-local helpers evaluate a list's pose at a time
// (animationPose) and blend two poses (animationBlend).
// Was: TracksAnimation.h / TracksAnimation.cpp (this file only keeps its name; nothing was folded into it).
// Specs: docs/formats/animation.md, docs/formats/video.md (the shipped video TRLs' sound signals).

namespace LyN::Events {
namespace {

// The cue's payload (0x841F30), 17 bytes: the spec flags (u16), then the fields below.
constexpr size_t kAnimationPayloadSize = 17;        // the payload's size in bytes
constexpr size_t kSpecFlagsOffset = 0;              // the cue's spec flags (u16)
constexpr size_t kBlendFramesOffset = 3;            // the blend length in frames (u16)
constexpr size_t kResourceOffset = 5;               // the track list's resource key (u32, resolved by keyAt)
constexpr size_t kPreviousElapsedFramesOffset = 9;  // [I] the frames the previous cue had run (u16)
constexpr size_t kStartFrameOffset = 11;            // the start frame (u16)
constexpr size_t kFrequencyOffset = 13;             // the cue frequency (f32)
constexpr u16 kSpecFlagRootMotion = 4;              // the magic box moves the bound object

// The cue record's flags and the transport's per-track state flags (Transport.cpp).
constexpr u16 kCueFlagInactive = 2;       // [I] such a cue carries no animation (the transport skips flags & 6)
constexpr u16 kTrackStateCueApplied = 4;  // set once the track's cue has been applied

// 0x841F30: the time within the list is less its duration while it passes it by more than 0.0001
constexpr f32 kListEndTolerance = 0.0001f;
constexpr f32 kMinimumLoopDuration = 1e-7f;  // [I] a list no longer than this is not looped

// The type-1 (sound) signals (0x84BDA0) and their flags (0xCB0534).
constexpr u32 kSignalTypeSound = 1;
constexpr u32 kSignalFlagStopOnOut = 2;  // m_flags bit 1: the sound stops when the signal ends

constexpr int kMatrixElements = 16;  // the elements of a 4x4 matrix

void animationPose(const LyN::EdgeAnimation::AnimationTrackList& list, const LyN::Skeleton::Skeleton& skeleton,
                   f32 time, std::vector<Gear::Mat4>& locals, std::vector<Gear::Mat4>& owners) {
    if (!list.hasAnimation() || !skeleton.edge()) return;
    const f32 duration = list.duration();

    // 0x841F30 (its loops for the cue's list and for the blend's previous one): the time
    // less the list's duration while it passes it by more than 0.0001, then kept within
    // [0, duration]. A cue as long as its list ends on the list's last frame, not its first.
    if (duration > kMinimumLoopDuration) {
        while (duration + kListEndTolerance < time) time -= duration;
    }

    time = std::clamp(time, 0.0f, duration);
    const LyN::EdgeAnimation::Leaf leaf{&list.animation(), list.animation().headerSize(), 0, time};
    std::vector<LyN::EdgeAnimation::Matrix> edgeLocals, edgeOwners;
    LyN::EdgeAnimation::evaluate({}, std::span<const LyN::EdgeAnimation::Leaf>(&leaf, 1), *skeleton.edge(),
                                 skeleton.parents(), edgeLocals, edgeOwners);
    if (edgeLocals.size() != skeleton.bones().size() || edgeOwners.size() != edgeLocals.size()) return;

    locals.resize(edgeLocals.size());
    owners.resize(edgeOwners.size());
    for (size_t j = 0; j < edgeLocals.size(); ++j) {
        for (int i = 0; i < kMatrixElements; ++i) {
            locals[j].m[i] = edgeLocals[j][size_t(i)];
            owners[j].m[i] = edgeOwners[j][size_t(i)];
        }
    }
}

// 0x841C70 blends each local bone's 3x3 through 0xB61D70, and its
// translation through 0x4A0830. Parent-owner matrices are rebuilt afterward.
void animationBlend(std::vector<Gear::Mat4>& locals, std::vector<Gear::Mat4>& owners,
                    const std::vector<Gear::Mat4>& previous, const LyN::Skeleton::Skeleton& skeleton, f32 alpha) {
    if (previous.size() != locals.size()) return;
    alpha = std::clamp(alpha, 0.0f, 1.0f);
    for (size_t j = 0; j < locals.size(); ++j) {
        const Gear::Mat4 rotation = LyN::Math::quatMatrix(
            LyN::Math::slerp(LyN::Math::matrixQuat(previous[j]), LyN::Math::matrixQuat(locals[j]), alpha));
        Gear::Mat4 blended = rotation;

        for (int i = 0; i < 3; ++i) {
            blended.at(i, 3) = previous[j].at(i, 3) * (1 - alpha) + locals[j].at(i, 3) * alpha;
        }

        locals[j] = blended;

        const i32 father = skeleton.parents()[j];
        owners[j] = father < 0 ? blended : LyN::Math::mul(blended, owners[size_t(father)]);
    }
}

}  // namespace

// 0x841F30's root motion (the event's own flag 4, +0x18 of 0x770D20's seek, is set only on the nested
// runners of 0x83AF50 and the type-19 tracks, which have no type-17 tracks of their own; so the path
// of a plain event). The list's magic box is sampled alone at the cue's start time on the cue's first
// application (the track state's bit 4 not yet set), else it is the last frame's pose (local 0); its
// rigid inverse is the base. A frame whose time went back (the list looped) takes the box at the list's
// end and then at 0 (0x6E9410's mode 1) and the base is the box at 0: the stretch to the end is lost, as
// in the exe (its running sum D is never read). After the pose, the move = the new box x the base, and
// the object's matrix = that move x the object's matrix (0x4B0EE0 twice, 0xB652B0 reading the object's
// block, 0xB647E0 and 0x62F880(1, 1) setting it).
void AnimationTrack::rootMotionApply(EventModifier& event, size_t track, LyN::Objects::GameObject& target,
                                     const LyN::EdgeAnimation::AnimationTrackList& list,
                                     const LyN::EdgeAnimation::Skeleton& skeleton, f32 baseTime, f32 poseTime,
                                     const Gear::Mat4& poseMagicBox) {
    const bool first = !(event.transport().state(track).flags & kTrackStateCueApplied);
    const f32 duration = list.duration();
    Gear::Mat4 held;

    if (first || !haveMagicBox_) {
        playerTime_ = baseTime;
        held = LyN::Actions::magicBoxSample(list.animation(), skeleton, playerTime_);
    } else {
        held = magicBox_;
    }

    Gear::Mat4 base = LyN::Math::rigidInverse(held);  // 0x478360
    if (poseTime - playerTime_ < 0.0f) {
        playerTime_ = 0.0f;
        base = LyN::Math::rigidInverse(LyN::Actions::magicBoxSample(list.animation(), skeleton, 0.0f));
    }

    // the player's advance (0x6E3940): its time plus the step, kept at the list's end
    playerTime_ = playerTime_ + (poseTime - playerTime_);
    if (duration < playerTime_) playerTime_ = duration;

    const Gear::Mat4 move = LyN::Math::mul(poseMagicBox, base);
    Gear::Mat4 object = target.matrix;  // 0xB652B0: the rotation rows, the translation, the w lanes
    object.m[3] = object.m[7] = object.m[11] = 0.0f;
    object.m[15] = 1.0f;

    const Gear::Mat4 placed = LyN::Math::mul(move, object);
    target.matrixSetM44(&placed);
    magicBox_ = poseMagicBox;
    haveMagicBox_ = true;
}

void AnimationTrack::stopSounds(EventModifier& event) {
    // The in-flight signal records end: their sounds stop when the signal's m_flags has bit 1
    if (LyN::Sound::System* sound = event.owner() ? event.owner()->world().eventSound() : nullptr) {
        for (const auto& [signal, instance] : sounds_) {
            if (signal->flags & kSignalFlagStopOnOut) sound->stop(instance);
        }
    }

    sounds_.clear();
}

void AnimationTrack::stop(EventModifier& event) {
    stopSounds(event);
    key_ = 0;
    list_.reset();
    previousKey_ = 0;
    previousList_.reset();
    time_ = 0;
    haveMagicBox_ = false;
    playerTime_ = 0;
}

void AnimationTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    (void)fraction;

    // The type-17 vt+0x38 is 0x841F30. Its zero-blend route takes the
    // serialized TRL, converts startFrame through the TRL frame
    // delay and the cue frequency, and calls 0x6E92F0 to evaluate that
    // leaf onto the bound object's class-6 skeleton. The nine shipped
    // nonzero-blend cues evaluate the previous cue's TRL at its ending
    // time plus this cue's elapsed time, then blend the local bones.
    // The whole routine stays one function, as the exe's 0x841F30 is (cutting the signal part into a step would
    // change the compiled code).
    const EventComponent& file = event.component();
    const EventTrackRef& trackRef = file.timeline.tracks[track];
    if (cue >= trackRef.cues.size()) return;

    const EventCueRef& cueRef = trackRef.cues[cue];
    if (cueRef.flags & kCueFlagInactive || cueRef.payloadSize != kAnimationPayloadSize) return;

    LyN::Objects::GameObject* target = event.targetObject(track);
    if (!target) return;

    auto* skeletonModifier = dynamic_cast<LyN::Skeleton::Modifier*>(target->modifier(LyN::Skeleton::kComponent, 0));
    if (!skeletonModifier || !skeletonModifier->skeleton().edge()) return;

    LyN::World::Objects& world = event.owner()->world();
    const auto data = file.trackList.data();
    const size_t payload = cueRef.payload;
    const u16 blendFrames = Gear::readU16(data.data() + payload + kBlendFramesOffset);
    const u32 resource =
        file.trackList.keyAt(payload + kResourceOffset, Gear::readU32(data.data() + payload + kResourceOffset));

    if (!resource) return;

    if (key_ != resource) {
        stopSounds(event);
        time_ = 0;
        auto bytes = world.library().read(resource);
        if (!bytes) throw Gear::LoadError(Gear::format("EVE animation %08X is absent", resource));
        list_ = std::make_shared<const LyN::EdgeAnimation::AnimationTrackList>(
            LyN::EdgeAnimation::AnimationTrackList::load(LyN::Resource::Resource(std::move(*bytes))));
        key_ = resource;
    }

    const LyN::EdgeAnimation::AnimationTrackList& list = *list_;
    if (!list.hasAnimation()) return;

    const f32 frequency = Gear::readF32(data.data() + payload + kFrequencyOffset);
    if (!(frequency > 0)) return;

    const f32 start = f32(Gear::readU16(data.data() + payload + kStartFrameOffset)) * list.frameDelay();
    const f32 cueTime = event.transport().state(track).cueTime;
    const f32 time = (start / frequency + cueTime) * frequency;

    if (time < time_) {
        // 0x841F30 sends the player back to zero before advancing a
        // negative elapsed time. Its in-flight signal records end here.
        stopSounds(event);
        time_ = 0;
    }

    const auto& poseSkeleton = skeletonModifier->skeleton();

    // 0x841F30: the time within the list, less its duration while it passes it by more than 0.0001
    // (the cue's base time, its start frame's, then going to 0), then kept within [0, duration]
    f32 poseTime = time;
    f32 baseTime = start;
    const f32 duration = list.duration();

    if (duration > kMinimumLoopDuration) {
        while (duration + kListEndTolerance < poseTime) {
            poseTime -= duration;
            baseTime = 0.0f;
        }
    }

    poseTime = std::clamp(poseTime, 0.0f, duration);

    std::vector<Gear::Mat4> poseLocals, poseOwners;
    animationPose(list, poseSkeleton, poseTime, poseLocals, poseOwners);
    if (poseLocals.empty()) return;

    // The cue's spec flag 4 (its payload's first u16, the cue record's +8): the magic box moves the object
    const bool rootMotion = (Gear::readU16(data.data() + payload + kSpecFlagsOffset) & kSpecFlagRootMotion) != 0;
    const Gear::Mat4 magicBoxNow = poseLocals[0];  // before the blend: the exe puts the new list's back in local 0
    const f32 blendDuration = f32(blendFrames) * file.timeline.frameDelay;

    if (blendDuration > 0 && cueTime < blendDuration && cue > 0) {
        // 0x841F30 reads the prior cue's resource, start frame, duration
        // and frequency. Its advancing old pose continues across the
        // transition until 0x841C70's per-bone blend reaches one.
        const EventCueRef& previous = trackRef.cues[cue - 1];
        if (!(previous.flags & kCueFlagInactive) && previous.payloadSize == kAnimationPayloadSize) {
            const size_t previousPayload = previous.payload;
            const u32 previousResource = file.trackList.keyAt(
                previousPayload + kResourceOffset, Gear::readU32(data.data() + previousPayload + kResourceOffset));

            if (previousResource) {
                if (previousKey_ != previousResource) {
                    auto bytes = world.library().read(previousResource);
                    if (!bytes)
                        throw Gear::LoadError(Gear::format("EVE previous animation %08X is absent", previousResource));
                    previousList_ = std::make_shared<const LyN::EdgeAnimation::AnimationTrackList>(
                        LyN::EdgeAnimation::AnimationTrackList::load(LyN::Resource::Resource(std::move(*bytes))));
                    previousKey_ = previousResource;
                }

                const LyN::EdgeAnimation::AnimationTrackList& previousAnimation = *previousList_;
                const f32 previousFrequency = Gear::readF32(data.data() + previousPayload + kFrequencyOffset);
                if (previousFrequency > 0) {
                    const f32 previousStart = f32(Gear::readU16(data.data() + previousPayload + kStartFrameOffset)) *
                                              previousAnimation.frameDelay();
                    const f32 previousElapsed =
                        f32(Gear::readU16(data.data() + previousPayload + kPreviousElapsedFramesOffset)) *
                        file.timeline.frameDelay;
                    std::vector<Gear::Mat4> previousLocals, previousOwners;

                    animationPose(previousAnimation, poseSkeleton,
                                  (previousStart / previousFrequency + previousElapsed + cueTime) * previousFrequency,
                                  previousLocals, previousOwners);
                    animationBlend(poseLocals, poseOwners, previousLocals, poseSkeleton, cueTime / blendDuration);
                }
            }
        }
    }

    skeletonModifier->poseSet(poseLocals, poseOwners);
    skeletonModifier->posedSet();
    if (rootMotion) {
        rootMotionApply(event, track, *target, list, *poseSkeleton.edge(), baseTime, poseTime, magicBoxNow);
    }

    // 0x841F30 calls 0x6E92F0, which visits the TRL signal lists through
    // 0x6E3840/0x776E50. For each crossed type-1 sound, 0x835A10 invokes
    // 0x84BDA0: kIn plays the target's class-22 kit bank/item with
    // 0x84BE60 -> 0x812720; kOut stops it through 0x84BF30 -> 0x812880
    // only when m_flags has bit 1. Type-0 id signals have empty vt+4
    // (0xBC68D0). The shipped video TRLs' sound signals all use rank 0,
    // bank 0 and channel 255.
    if (LyN::Sound::System* sound = world.eventSound(); sound && list.duration() > 0) {
        const f32 previousTime = time_;
        const f32 period = list.duration();
        auto* kitModifier = dynamic_cast<LyN::Sound::KitModifier*>(target->modifier(LyN::Sound::kComponentSoundKit, 0));

        for (const LyN::EdgeAnimation::SignalList& group : list.signalLists()) {
            for (const LyN::EdgeAnimation::Signal& signal : group.signals) {
                if (signal.type != kSignalTypeSound) continue;

                const i64 firstCycle = i64(std::floor(previousTime / period));
                const i64 lastCycle = i64(std::floor(time / period));
                for (i64 cycle = firstCycle; cycle <= lastCycle; ++cycle) {
                    const f32 begin = f32(cycle) * period + signal.time;
                    const f32 end = begin + signal.length;
                    if (begin > time || previousTime >= end) continue;  // 0x776E50

                    auto playing = sounds_.find(&signal);
                    if (playing == sounds_.end()) {
                        u32 instance = 0;
                        if (kitModifier && signal.id == 0) {
                            LyN::Sound::PlayParams params;
                            params.positioned = true;
                            params.position = target->posGet();
                            params.owner = LyN::Sound::modifierOwner(kitModifier);
                            for (int axis = 0; axis < 3; ++axis) {
                                params.axes[axis] = {target->matrix.at(0, axis), target->matrix.at(1, axis),
                                                     target->matrix.at(2, axis)};
                            }

                            instance = sound->playKitItem(kitModifier->kit(), signal.soundId, params, signal.soundBank);
                            if (Gear::traceOn(Gear::Channel::Eve))
                                Gear::trace(Gear::Channel::Eve,
                                            "EVE %08X animation sound track %zu item %u bank %u -> %u\n",
                                            event.fileKey(), track, signal.soundId, signal.soundBank, instance);
                        }

                        playing = sounds_.emplace(&signal, instance).first;
                    }

                    if (end <= time) {
                        if (signal.flags & kSignalFlagStopOnOut) sound->stop(playing->second);
                        sounds_.erase(playing);
                    } else if (playing->second) {
                        sound->setPosition(playing->second, target->posGet());
                    }
                }
            }
        }

        for (const auto& [signal, instance] : sounds_) {
            if (instance) sound->setPosition(instance, target->posGet());
        }
    }

    time_ = time;
}

}  // namespace LyN::Events
