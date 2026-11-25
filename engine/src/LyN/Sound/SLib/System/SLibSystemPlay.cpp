#include "Sound/SLib/System/SLibSystem.h"

#include <functional>

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <cstring>
#include <sstream>

#include "Gear/Logging/Log.h"
#include "Sound/SLib/Mixer/Positioning.h"
#include "Sound/SLib/Resources/Set.h"
#include "Sound/SLib/System/SystemState.h"

// SLibSystemPlay (source): the calls a caller makes on an instance once the system exists.
//  - play and playHole: build an instance (a resource, or a hole that plays nothing for a time), start it, hand out
//    its id; playBankItem and playKitItem pick the resource from a sound bank or a sound kit.
//  - stop and destroy: the fading stop and the instant one; startDelaySet and volumeAdd schedule and adjust an
//    instance; duration, playing, pending and playPosition ask about it.
//  - the instance getters and setters: committedVolume, positionOf, instances, owner, setPosition, followPosition,
//    setVolume, the instance and global parameters (setParam, setInstanceParam, instanceParam) and activateInsert.
//  - the gamecode's helpers: playing and stop on an InstanceList, and ItemPlayer::play (the sound helper a gamecode
//    object plays a kit's bank item through).
// Was: system.cpp (the old snd::System source, split by what the member functions do in wave 5.5b):
// lines 838 to 972, 1194 to 1339 and 2443 to the end of the old file.

namespace LyN::Sound {

namespace {

// How far duration() follows a set into the sets its files name
constexpr int kMaxWaveSearchDepth = 4;

// The set play mode with one slot per audio language (DAT_00DA7650, 0x5C2D80; me_PlayMode 7): duration() reads slot 0
constexpr u32 kPlayModeLanguage = 7;

// The bone number that means "the object itself" (0xFF, 0x5CD8E0)
constexpr u32 kNoBone = 0xFF;

// SND_InstanceParamSet's slots (0xC32B90): instance parameters 0..15 and global parameters 0..31
constexpr u32 kInstanceParamSlots = 16;
constexpr u32 kGlobalParamSlots = 32;

// The user inserts are insert types 8..23, set by SND_InstanceInsertActivate's index (8 + index)
constexpr u32 kUserInsertTypeFirst = 8;
constexpr u32 kUserInsertTypeEnd = 24;

// A user insert's state (+0x08, UserState::state)
constexpr int kInsertStateInactive = 0;
constexpr int kInsertStateLive = 1;
constexpr int kInsertStateMoving = 2;
constexpr int kInsertStateHeld = 3;
constexpr int kInsertStateParked = 4;

}  // namespace

System::InstanceId System::play(u32 key, u32 type, const PlayParams& params) {
    auto instance = std::make_unique<Instance>();
    instance->key = key;
    instance->type = type;
    instance->params = params;

    // A multi-player makes its children (the pick, the sets' creation draws) at its start (0x5DAED0 -> 0x5DB5A0), so a
    // deferred one (play flag 0x20: every gamecode play) makes them at the update that starts it, after the draws of
    // the other instances' creation in the frame
    const bool childrenAtStart = params.deferred && type == u32(SlibType::MultiPlayer);
    if (childrenAtStart) {
        instance->childrenPending = true;
    } else {
        addChild(*instance, key, type, 0);
        for (SetPlay& setPlay : instance->sets) createSet(*instance, setPlay);
    }

    if (params.deferred) {
        // Play flag 0x20 (0x5C3860): the start waits for the next update (0x5C24E0)
        if (!childrenAtStart && instance->sets.empty() && instance->snapshots.empty()) return 0;
        instance->pending = true;
    } else {
        startInstance(*instance);
    }

    // Preserve the flattened child slots: multi-player groups refer to their
    // ranges, including a first child that was refused or ended at start.
    if (!childrenAtStart &&
        std::none_of(instance->sets.begin(), instance->sets.end(),
                     [](const SetPlay& setPlay) { return !setPlay.finished; }) &&
        instance->snapshots.empty())
        return 0;

    instance->id = nextId_++;
    if (nextId_ == 0) nextId_ = 1;

    // 0x5C3860: started while a level is paused (+0x68), held at once (0x5D5470), unless exempt
    if (pausedLevels_) {
        for (SetPlay& setPlay : instance->sets) pauseFlagsSet(setPlay, pausedLevels_);
        for (Snapshot& snapshot : instance->snapshots) snapshot.pauseFlags |= pausedLevels_ & ~snapshot.exempt;
    }

    applyGains(*instance);

    const InstanceId id = instance->id;
    instances_.push_back(std::move(instance));
    return id;
}

System::InstanceId System::playHole(f32 duration, bool loop, const PlayParams& params) {
    // 0x5C3860 with SLib's hole (DAT_00D9B79C, +0x10 its duration): the instance 0x5DB6E0 (vtable
    // 0xC8C750), its +0xC the loop flag; started at once or by the update (play flag 0x20)
    auto instance = std::make_unique<Instance>();
    instance->params = params;
    instance->hole.used = true;
    instance->hole.loop = loop;
    instance->hole.duration = duration;

    if (params.deferred)
        instance->pending = true;
    else
        startInstance(*instance);

    instance->id = nextId_++;
    if (nextId_ == 0) nextId_ = 1;

    const InstanceId id = instance->id;
    instances_.push_back(std::move(instance));

    return id;
}

void System::destroy(InstanceId id) {
    // SLib vt+8 (0x5C1C20 -> the instance's vt+0x64; a set's 0x5C72B0 releases its tracks at once)
    Instance* instance = find(id);
    if (!instance || instance->ended) return;

    for (SetPlay& setPlay : instance->sets) {
        signalsEnd(setPlay);  // 0x5C72B0 releases the set (0x5C83C0) before its voices
        for (Track& track : setPlay.tracks) mixer_.stop(track.voice);
        setPlay.finished = true;
    }

    for (Snapshot& snapshot : instance->snapshots) snapshot.state = 0;

    instance->hole.playing = false;
    instance->pending = false;
    instance->ended = true;
}

void System::startDelaySet(InstanceId id, f32 seconds) {
    // 0x5D5820: within 1e-7 of 0 the delay (+0xD0) is cleared (and a waiting start requested again,
    // +0x14 = 1, unless the instance is over: a pending one here); else +0xD0 = the clock + seconds
    Instance* instance = find(id);
    if (!instance || instance->ended) return;

    instance->startDelay = std::fabs(seconds) <= 1e-7f ? 0.0f : seconds;
}

void System::volumeAdd(InstanceId id, Millibel volume) {
    if (Instance* instance = find(id)) instance->frameVolume += volume;
}

Millibel System::committedVolume(InstanceId id) const {
    const Instance* instance = find(id);
    return instance ? instance->committed : 0;
}

System::InstanceId System::playBankItem(u32 bankKey, u32 item, const PlayParams& params) {
    auto soundBank = bank(bankKey);
    if (!soundBank || item >= soundBank->items.size()) return 0;

    const Bank::Item& bankItem = soundBank->items[item];
    return bankItem.key ? play(bankItem.key, bankItem.type, params) : 0;
}

System::InstanceId System::playKitItem(const SoundKit& kit, u32 item, const PlayParams& params, u32 bankIndex) {
    if (!kit.useBank || bankIndex >= kit.banks.size()) return 0;
    return playBankItem(kit.banks[bankIndex], item, params);
}

void System::stop(InstanceId id) {
    // 0x5D5560(2): the request word set (the start one a deferred play waits with replaced by it) and the start delay
    // (+0xD0) dropped; the stop itself is run at the instance's turn in the next update (0x5D5500, stopInstance)
    Instance* instance = find(id);
    if (!instance || instance->stopping || instance->stopRequested || instance->ended) return;

    instance->stopRequested = true;
    instance->startDelay = 0;
}

void System::stopInstance(Instance& target) {
    // 0x5D5500, request 2: unless the instance is stopping or over already, the stop of 0x5C85F0 and the others
    target.stopRequested = false;
    if (target.stopping || target.ended) return;

    Instance* instance = &target;
    instance->stopping = true;
    instance->pending = false;  // a deferred one's start request replaced by the stop's (0x5D5560(2))

    for (SetPlay& setPlay : instance->sets) {
        if (setPlay.finished) continue;

        // The set instance's stop (0x5C85F0) by its play mode: a sequence goes on to the file its stop
        // flags give (0x5E3E20 / 0x5E3CB0, 0x5E41B0 / 0x5E40D0), a chain to its tail (0x5E2790, 0x5E35B0);
        // the others' files are stopped
        modeStop(setPlay);
        updateUsers(*instance, setPlay, 2);  // stop (0x5CC320)
        if (!setPlay.set) continue;

        if (const Insert* fadeOut = setPlay.set->insert(Insert::kFadeOut))
            instance->stopDuration = std::max(instance->stopDuration, fadeOut->duration);
    }

    for (Snapshot& snapshot : instance->snapshots) stopSnapshot(snapshot);

    if (instance->stopDuration <= 0) {
        bool alive = false;
        for (SetPlay& setPlay : instance->sets) {
            if (setPlay.seqStopping && !setPlay.finished) {  // its outro plays on
                alive = true;
                continue;
            }

            for (Track& track : setPlay.tracks) mixer_.stop(track.voice);
            setPlay.finished = true;
        }

        if (!alive && !instance->snapshotsAlive()) instance->ended = true;
    }
}

f32 System::duration(u32 key, u32 type) {
    // the resource's wave (vt+0x14), at most a few levels down
    std::function<u32(u32, u32, int)> waveOf = [&](u32 resourceKey, u32 resourceType, int depth) -> u32 {
        if (resourceType == u32(SlibType::Wave)) return resourceKey;
        if (resourceType != u32(SlibType::Set) || depth > kMaxWaveSearchDepth) return 0;

        const std::shared_ptr<const SoundSet> soundSet = set(resourceKey);
        if (!soundSet) return 0;

        if (soundSet->playMode == kPlayModeLanguage) {  // one slot per audio language: its first file
            return soundSet->files.empty() ? 0 : waveOf(soundSet->files[0], soundSet->fileTypes[0], depth + 1);
        }

        for (size_t i = 0; i < soundSet->files.size(); i++)
            if (const u32 wave = waveOf(soundSet->files[i], soundSet->fileTypes[i], depth + 1)) return wave;
        return 0;
    };

    const u32 wave = waveOf(key, type, 0);
    const WaveFormat* format = wave ? waveFormat(wave) : nullptr;

    return format && format->sampleRate ? f32(format->frames()) / f32(format->sampleRate) : 0.0f;
}

bool System::playing(InstanceId id) const {
    const Instance* instance = find(id);
    return instance && !instance->ended;
}

bool System::pending(InstanceId id) const {
    const Instance* instance = find(id);
    return instance && !instance->ended && instance->pending;
}

std::optional<f32> System::playPosition(InstanceId id) const {
    // slib::ai vt+0x78 (0xC32E10) asks the instance's vt+0x18: a set forwards to its wave voice (0x5C8FC0, 1 without one),
    // a wave is 1 (0x5DA460), a multi-player and a scene mix are 0 (0x404A30): those have no clock. vt+0x7C (0xC32F30 ->
    // 0x5D6130) is the voice's position (vt+0x10: 0x5CA3F0 -> 0x5D4A20, the platform voice's samples played, 0x5E80E0)
    // over the wave's rate (the wave info's +0x30); a looping voice's channel 0 is held within the wave's length (0x5CA3F0).
    const Instance* instance = find(id);
    if (!outputPresent_ || !instance || instance->ended) return std::nullopt;
    if (instance->type != u32(SlibType::Set) && instance->type != u32(SlibType::Wave)) return std::nullopt;

    for (const SetPlay& setPlay : instance->sets) {
        for (const Track& track : setPlay.tracks) {
            if (!track.voice) continue;

            f64 frames = mixer_.playedFrames(track.voice);

            // [I] A voice that has played out and that SLib has not yet let go (the instance ends at the next update): its
            // samples played stay at the wave's length. The mixer drops the finished voice (playedFrames then reads 0), which
            // would put an event's sound track back to its start for the frame between the end and the update: the track
            // would play its whole cue again (Sondra's cinematic, swamp M09: the sound is 3.84 s, its cue 3.85 s; the event,
            // the dialogue line and the objective that waits on it all ran twice). docs/deviations.md (T332)
            if (frames == 0 && !track.loops && track.frames && !instance->stopping && !setPlay.finished &&
                !mixer_.playing(track.voice))
                frames = f64(track.frames);
            if (track.loops && track.frames) frames = std::fmod(frames, f64(track.frames));

            return track.formatRate ? f32(frames / f64(track.formatRate)) : 0.0f;
        }
    }

    return 0.0f;
}

std::optional<Gear::Vec3> System::positionOf(InstanceId id) const {
    const Instance* instance = find(id);
    if (!instance || !instance->params.positioned) return std::nullopt;
    return instance->params.position;
}

std::vector<System::InstanceId> System::instances(u32 key) const {
    std::vector<InstanceId> ids;
    for (const auto& instance : instances_)
        if (instance->key == key && !instance->ended) ids.push_back(instance->id);
    return ids;
}

Owner System::owner(InstanceId id) const {
    const Instance* instance = find(id);
    return instance ? instance->params.owner : 0;
}

void System::setPosition(InstanceId id, Gear::Vec3 position) {
    Instance* instance = find(id);
    if (!instance) return;

    // 0x5C8370 (vt+0x1C) first lets go of the keyed probe the set shares (0x5D01C0 with no object: the set's own probe
    // runs again), then 0x5D58A0 stores the position and clears the position object (+0x9C = 0, bone 0xFF)
    if (instance->positionObject)
        for (SetPlay& setPlay : instance->sets)
            if (setPlay.probeListed) keyedFollow(setPlay, nullptr, kNoBone, nullptr);

    instance->positionObject = nullptr;
    instance->positionBone = kNoBone;
    instance->params.position = position;
}

void System::followPosition(InstanceId id, Gear::Vec3 position) {
    if (Instance* instance = find(id)) instance->params.position = position;
}

void System::setVolume(InstanceId id, Millibel volume) {
    if (Instance* instance = find(id)) instance->params.volume = volume;
}

bool System::setParam(InstanceId id, u32 paramId, f32 value) {
    if (paramId - kInstanceParamId < kInstanceParamSlots) {
        setInstanceParam(id, paramId - kInstanceParamId, value);
        return true;
    }

    if (paramId - kGlobalParamId < kGlobalParamSlots) {
        gameParams_[paramId - kGlobalParamId] = value;
        return true;
    }

    return false;
}

void System::setInstanceParam(InstanceId id, u32 index, f32 value) {
    Instance* instance = find(id);
    if (instance && index < kInstanceParamSlots) instance->instanceParams[index] = value;
}

f32 System::instanceParam(InstanceId id, u32 index) const {
    const Instance* instance = find(id);
    return instance && index < kInstanceParamSlots ? instance->instanceParams[index] : 0.0f;
}

void System::activateInsert(InstanceId id, u32 index, bool on) {
    Instance* instance = find(id);
    if (!instance || index + kUserInsertTypeFirst >= kUserInsertTypeEnd) return;

    for (SetPlay& setPlay : instance->sets) {
        for (UserState& user : setPlay.users) {
            if (user.in->type != index + kUserInsertTypeFirst) continue;

            if (on) {
                if (user.state == kInsertStateInactive || user.state == kInsertStateMoving ||
                    user.state == kInsertStateHeld)
                    user.state = kInsertStateLive;
            } else {
                user.state = kInsertStateInactive;
                if (user.in->flags & Insert::kUserStopToMin) {
                    if (auto userCurve = curve(user.in->curveKey)) {
                        user.x = userCurve->minX;
                        user.y = userCurve->evaluate(userCurve->minX);
                    }
                }

                if (user.in->flags & Insert::kUserStopState4) user.state = kInsertStateParked;
            }

            break;  // 0x5C6E50 takes the first insert of that type
        }
    }
}

// ---- Gamecode helpers ----

bool playing(const System& system, const InstanceList& list) {
    return std::any_of(list.ids.begin(), list.ids.end(), [&](System::InstanceId id) { return system.playing(id); });
}

void stop(System& system, InstanceList& list) {
    for (System::InstanceId id : list.ids) {
        if (list.item != -1 && system.playing(id)) system.stop(id);
    }

    list.item = -1;
}

System::InstanceId ItemPlayer::play(InstanceList& list, const SoundKit& kit, u32 item, const PlayParams& params,
                                    i32 switchVariable, i32 switchValue, bool force) {
    // FUN_10039F00: no restart while the list's item still plays.
    if (!list.untracked && !list.ids.empty() && !force && LyN::Sound::playing(system_, list) &&
        list.item == i32(item)) {
        return list.ids.front();
    }

    // FUN_1003A1C0
    if (switchVariable >= 0 && switchValue >= 0) system_.setSwitch(params.owner, u32(switchVariable), u32(switchValue));

    System::InstanceId id = 0;
    if (list.untracked) {
        id = system_.playKitItem(kit, item, params);  // SND_Play
    } else {
        if (reset_) {
            LyN::Sound::stop(system_, list);  // FUN_1003A440
            list.ids.clear();
            list.item = i32(item);
            reset_ = false;
        }

        id = system_.playKitItem(kit, item, params);
        list.ids.push_back(id);
    }

    reset_ = true;
    return id;
}

}  // namespace LyN::Sound
