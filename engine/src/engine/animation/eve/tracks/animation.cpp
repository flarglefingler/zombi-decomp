#include "eve/tracks/animation.h"

#include <algorithm>
#include <cmath>
#include <span>
#include <vector>

#include "anim/track_list.h"
#include "core/log.h"
#include "edge/blend.h"
#include "eve/event_modifier.h"
#include "mth/matrix.h"
#include "mth/quaternion.h"
#include "obj/game_object.h"
#include "skl/modifier.h"
#include "snd/slib/modifier_owner.h"
#include "snd/slib/system.h"
#include "snd/snk/kit_modifier.h"
#include "wor/objects.h"

namespace eve {
namespace {

void animationPose(const anim::TrackList& list, const skl::Skeleton& skeleton, f32 time,
                   std::vector<core::Mat4>& locals, std::vector<core::Mat4>& owners) {
    if (!list.hasAnimation() || !skeleton.edge()) return;
    const f32 duration = list.duration();
    // 0x841F30 (its loops for the cue's list and for the blend's previous one): the time
    // less the list's duration while it passes it by more than 0.0001, then kept within
    // [0, duration]. A cue as long as its list ends on the list's last frame, not its first.
    if (duration > 1e-7f) {
        while (duration + 0.0001f < time) time -= duration;
    }
    time = std::clamp(time, 0.0f, duration);
    const edge::Leaf leaf{&list.animation(), list.animation().headerSize(), 0, time};
    std::vector<edge::Matrix> l, o;
    edge::evaluate({}, std::span<const edge::Leaf>(&leaf, 1), *skeleton.edge(), skeleton.parents(), l, o);
    if (l.size() != skeleton.bones().size() || o.size() != l.size()) return;
    locals.resize(l.size()); owners.resize(o.size());
    for (size_t j = 0; j < l.size(); ++j)
        for (int i = 0; i < 16; ++i) {
            locals[j].m[i] = l[j][size_t(i)];
            owners[j].m[i] = o[j][size_t(i)];
        }
}

// 0x841C70 blends each local bone's 3x3 through 0xB61D70, and its
// translation through 0x4A0830. Parent-owner matrices are rebuilt afterward.
void animationBlend(std::vector<core::Mat4>& locals, std::vector<core::Mat4>& owners,
                    const std::vector<core::Mat4>& previous, const skl::Skeleton& skeleton, f32 alpha) {
    if (previous.size() != locals.size()) return;
    alpha = std::clamp(alpha, 0.0f, 1.0f);
    for (size_t j = 0; j < locals.size(); ++j) {
        const core::Mat4 rotation =
            mth::quatMatrix(mth::slerp(mth::matrixQuat(previous[j]), mth::matrixQuat(locals[j]), alpha));
        core::Mat4 blended = rotation;
        for (int i = 0; i < 3; ++i)
            blended.at(i,3) = previous[j].at(i,3) * (1-alpha) + locals[j].at(i,3) * alpha;
        locals[j] = blended;
        const i32 father = skeleton.parents()[j];
        owners[j] = father < 0 ? blended : mth::mul(blended, owners[size_t(father)]);
    }
}

}  // namespace

void AnimationTrack::stopSounds(EventModifier& event) {
    // The in-flight signal records end: their sounds stop when the signal's m_flags has bit 1
    if (snd::System* sound = event.owner() ? event.owner()->world().eventSound() : nullptr)
        for (const auto& [signal, instance] : sounds_)
            if (signal->flags & 2) sound->stop(instance);
    sounds_.clear();
}

void AnimationTrack::stop(EventModifier& event) {
    stopSounds(event);
    key_ = 0;
    list_.reset();
    previousKey_ = 0;
    previousList_.reset();
    time_ = 0;
}

void AnimationTrack::apply(EventModifier& event, size_t track, size_t cue, f32 fraction) {
    (void)fraction;
    // The type-17 vt+0x38 is 0x841F30. Its zero-blend route takes the
    // serialized TRL, converts startFrame through the TRL frame
    // delay and the cue frequency, and calls 0x6E92F0 to evaluate that
    // leaf onto the bound object's class-6 skeleton. The nine shipped
    // nonzero-blend cues evaluate the previous cue's TRL at its ending
    // time plus this cue's elapsed time, then blend the local bones.
    const EventComponent& file = event.component();
    const EventTrackRef& ref = file.timeline.tracks[track];
    if (cue >= ref.cues.size()) return;
    const EventCueRef& key = ref.cues[cue];
    if (key.flags & 2 || key.payloadSize != 17) return;
    obj::GameObject* target = event.targetObject(track);
    if (!target) return;
    auto* skeleton = dynamic_cast<skl::Modifier*>(target->modifier(skl::kComponent, 0));
    if (!skeleton || !skeleton->skeleton().edge()) return;
    wor::Objects& world = event.owner()->world();
    const auto data = file.trackList.data();
    const size_t p = key.payload;
    const u16 blendFrames = core::readU16(data.data() + p + 3);
    const u32 resource = file.trackList.keyAt(p + 5, core::readU32(data.data() + p + 5));
    if (!resource) return;
    if (key_ != resource) {
        stopSounds(event);
        time_ = 0;
        auto bytes = world.library().read(resource);
        if (!bytes) throw core::LoadError(core::format("EVE animation %08X is absent", resource));
        list_ = std::make_shared<const anim::TrackList>(anim::TrackList::load(res::Resource(std::move(*bytes))));
        key_ = resource;
    }
    const anim::TrackList& list = *list_;
    if (!list.hasAnimation()) return;
    const f32 frequency = core::readF32(data.data() + p + 13);
    if (!(frequency > 0)) return;
    const f32 start = f32(core::readU16(data.data() + p + 11)) * list.frameDelay();
    const f32 cueTime = event.transport().state(track).cueTime;
    const f32 time = (start / frequency + cueTime) * frequency;
    if (time < time_) {
        // 0x841F30 sends the player back to zero before advancing a
        // negative elapsed time. Its in-flight signal records end here.
        stopSounds(event);
        time_ = 0;
    }
    const auto& skel = skeleton->skeleton();
    std::vector<core::Mat4> l, o;
    animationPose(list, skel, time, l, o);
    if (l.empty()) return;
    const f32 blendDuration = f32(blendFrames) * file.timeline.frameDelay;
    if (blendDuration > 0 && cueTime < blendDuration && cue > 0) {
        // 0x841F30 reads the prior cue's resource, start frame, duration
        // and frequency. Its advancing old pose continues across the
        // transition until 0x841C70's per-bone blend reaches one.
        const EventCueRef& previous = ref.cues[cue-1];
        if (!(previous.flags & 2) && previous.payloadSize == 17) {
            const size_t q = previous.payload;
            const u32 oldKey = file.trackList.keyAt(q + 5, core::readU32(data.data() + q + 5));
            if (oldKey) {
                if (previousKey_ != oldKey) {
                    auto bytes = world.library().read(oldKey);
                    if (!bytes) throw core::LoadError(core::format("EVE previous animation %08X is absent", oldKey));
                    previousList_ = std::make_shared<const anim::TrackList>(
                        anim::TrackList::load(res::Resource(std::move(*bytes))));
                    previousKey_ = oldKey;
                }
                const anim::TrackList& old = *previousList_;
                const f32 oldFreq = core::readF32(data.data() + q + 13);
                if (oldFreq > 0) {
                    const f32 oldStart = f32(core::readU16(data.data() + q + 11)) * old.frameDelay();
                    const f32 oldElapsed = f32(core::readU16(data.data() + q + 9)) * file.timeline.frameDelay;
                    std::vector<core::Mat4> oldLocals, oldOwners;
                    animationPose(old, skel, (oldStart / oldFreq + oldElapsed + cueTime) * oldFreq,
                                  oldLocals, oldOwners);
                    animationBlend(l, o, oldLocals, skel, cueTime / blendDuration);
                }
            }
        }
    }
    skeleton->poseSet(l, o);
    skeleton->zd_PosedSet();
    // 0x841F30 calls 0x6E92F0, which visits the TRL signal lists through
    // 0x6E3840/0x776E50. For each crossed type-1 sound, 0x835A10 invokes
    // 0x84BDA0: kIn plays the target's class-22 kit bank/item with
    // 0x84BE60 -> 0x812720; kOut stops it through 0x84BF30 -> 0x812880
    // only when m_flags has bit 1. Type-0 id signals have empty vt+4
    // (0xBC68D0). The shipped video TRLs' sound signals all use rank 0,
    // bank 0 and channel 255.
    if (snd::System* sound = world.eventSound(); sound && list.duration() > 0) {
        const f32 oldTime = time_;
        const f32 period = list.duration();
        auto* kit = dynamic_cast<snd::KitModifier*>(target->modifier(snd::kComponentSoundKit, 0));
        for (const anim::SignalList& group : list.signalLists())
            for (const anim::Signal& signal : group.signals) {
                if (signal.type != 1) continue;
                const i64 first = i64(std::floor(oldTime / period));
                const i64 last = i64(std::floor(time / period));
                for (i64 cycle = first; cycle <= last; ++cycle) {
                    const f32 begin = f32(cycle) * period + signal.time;
                    const f32 end = begin + signal.length;
                    if (begin > time || oldTime >= end) continue; // 0x776E50
                    auto it = sounds_.find(&signal);
                    if (it == sounds_.end()) {
                        u32 instance = 0;
                        if (kit && signal.id == 0) {
                            snd::PlayParams params;
                            params.positioned = true;
                            params.position = target->zd_PosGet();
                            params.owner = snd::modifierOwner(kit);
                            for (int col = 0; col < 3; ++col)
                                params.axes[col] = {target->matrix.at(0,col), target->matrix.at(1,col),
                                                    target->matrix.at(2,col)};
                            instance = sound->playKitItem(kit->kit(), signal.soundId, params,
                                                          signal.soundBank);
                            if (core::debugTraces().eve)
                                LOG_INFO("EVE %08X animation sound track %zu item %u bank %u -> %u",
                                         event.fileKey(), track, signal.soundId, signal.soundBank, instance);
                        }
                        it = sounds_.emplace(&signal, instance).first;
                    }
                    if (end <= time) {
                        if (signal.flags & 2) sound->stop(it->second);
                        sounds_.erase(it);
                    } else if (it->second) sound->setPosition(it->second, target->zd_PosGet());
                }
            }
        for (const auto& [signal, instance] : sounds_)
            if (instance) sound->setPosition(instance, target->zd_PosGet());
    }
    time_ = time;
}

}  // namespace eve
