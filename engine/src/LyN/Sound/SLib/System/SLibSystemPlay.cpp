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

// SLibSystemPlay (source): play, stop, destroy and the instance getters and setters, and the gamecode helpers that play and stop an instance list.
// Was: system.cpp (the old snd::System source, split by what the member functions do in wave 5.5b):
// lines 838 to 972, 1194 to 1339 and 2443 to the end of the old file.

namespace LyN::Sound {

System::InstanceId System::play(u32 key, u32 type, const PlayParams& params) {
    auto inst = std::make_unique<Instance>();
    inst->key = key;
    inst->type = type;
    inst->params = params;
    addChild(*inst, key, type, 0);
    for (SetPlay& sp : inst->sets) createSet(*inst, sp);
    if (params.deferred) {
        // Play flag 0x20 (0x5C3860): the start waits for the next update (0x5C24E0)
        if (inst->sets.empty() && inst->snapshots.empty()) return 0;
        inst->pending = true;
    } else {
        startInstance(*inst);
    }

    // Preserve the flattened child slots: multi-player groups refer to their
    // ranges, including a first child that was refused or ended at start.
    if (std::none_of(inst->sets.begin(), inst->sets.end(), [](const SetPlay& sp) { return !sp.finished; }) &&
        inst->snapshots.empty())
        return 0;
    inst->id = nextId_++;
    if (nextId_ == 0) nextId_ = 1;

    // 0x5C3860: started while a level is paused (+0x68), held at once (0x5D5470), unless exempt
    if (pausedLevels_) {
        for (SetPlay& sp : inst->sets) pauseFlagsSet(sp, pausedLevels_);
        for (Snapshot& s : inst->snapshots) s.pauseFlags |= pausedLevels_ & ~s.exempt;
    }

    applyGains(*inst);
    const InstanceId id = inst->id;
    instances_.push_back(std::move(inst));
    return id;
}

System::InstanceId System::playHole(f32 duration, bool loop, const PlayParams& params) {
    // 0x5C3860 with SLib's hole (DAT_00D9B79C, +0x10 its duration): the instance 0x5DB6E0 (vtable
    // 0xC8C750), its +0xC the loop flag; started at once or by the update (play flag 0x20)
    auto inst = std::make_unique<Instance>();
    inst->params = params;
    inst->hole.used = true;
    inst->hole.loop = loop;
    inst->hole.duration = duration;
    if (params.deferred)
        inst->pending = true;
    else
        startInstance(*inst);
    inst->id = nextId_++;
    if (nextId_ == 0) nextId_ = 1;
    const InstanceId id = inst->id;
    instances_.push_back(std::move(inst));

    return id;
}

void System::destroy(InstanceId id) {
    // SLib vt+8 (0x5C1C20 -> the instance's vt+0x64; a set's 0x5C72B0 releases its tracks at once)
    Instance* inst = find(id);
    if (!inst || inst->ended) return;
    for (SetPlay& sp : inst->sets) {
        signalsEnd(sp);  // 0x5C72B0 releases the set (0x5C83C0) before its voices
        for (Track& t : sp.tracks) mixer_.stop(t.voice);
        sp.finished = true;
    }

    for (Snapshot& s : inst->snapshots) s.state = 0;
    inst->hole.playing = false;
    inst->pending = false;
    inst->ended = true;
}

void System::startDelaySet(InstanceId id, f32 seconds) {
    // 0x5D5820: within 1e-7 of 0 the delay (+0xD0) is cleared (and a waiting start requested again,
    // +0x14 = 1, unless the instance is over: a pending one here); else +0xD0 = the clock + seconds
    Instance* inst = find(id);
    if (!inst || inst->ended) return;
    inst->startDelay = std::fabs(seconds) <= 1e-7f ? 0.0f : seconds;
}

void System::volumeAdd(InstanceId id, Millibel volume) {
    if (Instance* inst = find(id)) inst->frameVolume += volume;
}

Millibel System::committedVolume(InstanceId id) const {
    const Instance* inst = find(id);
    return inst ? inst->committed : 0;
}

System::InstanceId System::playBankItem(u32 bankKey, u32 item, const PlayParams& params) {
    auto b = bank(bankKey);
    if (!b || item >= b->items.size()) return 0;
    const Bank::Item& it = b->items[item];
    return it.key ? play(it.key, it.type, params) : 0;
}

System::InstanceId System::playKitItem(const SoundKit& kit, u32 item, const PlayParams& params, u32 bankIndex) {
    if (!kit.useBank || bankIndex >= kit.banks.size()) return 0;
    return playBankItem(kit.banks[bankIndex], item, params);
}

void System::stop(InstanceId id) {
    Instance* inst = find(id);
    if (!inst || inst->stopping || inst->ended) return;
    inst->stopping = true;
    inst->pending = false;  // a deferred one's start request replaced by the stop's (0x5D5560(2))
    for (SetPlay& sp : inst->sets) {
        if (sp.finished) continue;

        // The set instance's stop (0x5C85F0) by its play mode: a sequence goes on to the file its stop
        // flags give (0x5E3E20 / 0x5E3CB0, 0x5E41B0 / 0x5E40D0), a chain to its tail (0x5E2790, 0x5E35B0);
        // the others' files are stopped
        modeStop(sp);
        updateUsers(*inst, sp, 2);  // stop (0x5CC320)
        if (!sp.set) continue;
        if (const Insert* fo = sp.set->insert(Insert::kFadeOut))
            inst->stopDuration = std::max(inst->stopDuration, fo->duration);
    }

    for (Snapshot& s : inst->snapshots) stopSnapshot(s);
    if (inst->stopDuration <= 0) {
        bool alive = false;
        for (SetPlay& sp : inst->sets) {
            if (sp.seqStopping && !sp.finished) {  // its outro plays on
                alive = true;
                continue;
            }

            for (Track& t : sp.tracks) mixer_.stop(t.voice);
            sp.finished = true;
        }

        if (!alive && !inst->snapshotsAlive()) inst->ended = true;
    }
}

f32 System::duration(u32 key, u32 type) {
    // the resource's wave (vt+0x14), at most a few levels down
    std::function<u32(u32, u32, int)> waveOf = [&](u32 k, u32 t, int depth) -> u32 {
        if (t == u32(SlibType::Wave)) return k;
        if (t != u32(SlibType::Set) || depth > 4) return 0;
        const std::shared_ptr<const SoundSet> s = set(k);
        if (!s) return 0;
        if (s->playMode == 7) return s->files.empty() ? 0 : waveOf(s->files[0], s->fileTypes[0], depth + 1);
        for (size_t i = 0; i < s->files.size(); i++)
            if (const u32 w = waveOf(s->files[i], s->fileTypes[i], depth + 1)) return w;
        return 0;
    };
    const u32 wave = waveOf(key, type, 0);
    const WaveFormat* f = wave ? waveFormat(wave) : nullptr;

    return f && f->sampleRate ? f32(f->frames()) / f32(f->sampleRate) : 0.0f;
}

bool System::playing(InstanceId id) const {
    const Instance* inst = find(id);
    return inst && !inst->ended;
}

bool System::pending(InstanceId id) const {
    const Instance* inst = find(id);
    return inst && !inst->ended && inst->pending;
}

std::optional<f32> System::playPosition(InstanceId id) const {
    // slib::ai vt+0x78 (0xC32E10) asks the instance's vt+0x18: a set forwards to its wave voice (0x5C8FC0, 1 without one),
    // a wave is 1 (0x5DA460), a multi-player and a scene mix are 0 (0x404A30): those have no clock. vt+0x7C (0xC32F30 ->
    // 0x5D6130) is the voice's position (vt+0x10: 0x5CA3F0 -> 0x5D4A20, the platform voice's samples played, 0x5E80E0)
    // over the wave's rate (the wave info's +0x30); a looping voice's channel 0 is held within the wave's length (0x5CA3F0).
    const Instance* inst = find(id);
    if (!outputPresent_ || !inst || inst->ended) return std::nullopt;
    if (inst->type != u32(SlibType::Set) && inst->type != u32(SlibType::Wave)) return std::nullopt;
    for (const SetPlay& sp : inst->sets) {
        for (const Track& t : sp.tracks) {
            if (!t.voice) continue;
            f64 frames = mixer_.playedFrames(t.voice);

            // [I] A voice that has played out and that SLib has not yet let go (the instance ends at the next update): its
            // samples played stay at the wave's length. The mixer drops the finished voice (playedFrames then reads 0), which
            // would put an event's sound track back to its start for the frame between the end and the update: the track
            // would play its whole cue again (Sondra's cinematic, swamp M09: the sound is 3.84 s, its cue 3.85 s; the event,
            // the dialogue line and the objective that waits on it all ran twice). docs/deviations.md (T332)
            if (frames == 0 && !t.loops && t.frames && !inst->stopping && !sp.finished && !mixer_.playing(t.voice))
                frames = f64(t.frames);
            if (t.loops && t.frames) frames = std::fmod(frames, f64(t.frames));

            return t.formatRate ? f32(frames / f64(t.formatRate)) : 0.0f;
        }
    }

    return 0.0f;
}

std::optional<Gear::Vec3> System::positionOf(InstanceId id) const {
    const Instance* inst = find(id);
    if (!inst || !inst->params.positioned) return std::nullopt;
    return inst->params.position;
}

std::vector<System::InstanceId> System::instances(u32 key) const {
    std::vector<InstanceId> ids;
    for (const auto& inst : instances_)
        if (inst->key == key && !inst->ended) ids.push_back(inst->id);
    return ids;
}

Owner System::owner(InstanceId id) const {
    const Instance* inst = find(id);
    return inst ? inst->params.owner : 0;
}

void System::setPosition(InstanceId id, Gear::Vec3 position) {
    Instance* inst = find(id);
    if (!inst) return;

    // 0x5C8370 (vt+0x1C) first lets go of the keyed probe the set shares (0x5D01C0 with no object: the set's own probe
    // runs again), then 0x5D58A0 stores the position and clears the position object (+0x9C = 0, bone 0xFF)
    if (inst->positionObject)
        for (SetPlay& sp : inst->sets)
            if (sp.probeListed) keyedFollow(sp, nullptr, 0xFF, nullptr);
    inst->positionObject = nullptr;
    inst->positionBone = 0xFF;
    inst->params.position = position;
}

void System::followPosition(InstanceId id, Gear::Vec3 position) {
    if (Instance* inst = find(id)) inst->params.position = position;
}

void System::setVolume(InstanceId id, Millibel volume) {
    if (Instance* inst = find(id)) inst->params.volume = volume;
}

bool System::setParam(InstanceId id, u32 paramId, f32 value) {
    if (paramId - kInstanceParamId < 16) {
        setInstanceParam(id, paramId - kInstanceParamId, value);
        return true;
    }

    if (paramId - kGlobalParamId < 32) {
        gameParams_[paramId - kGlobalParamId] = value;
        return true;
    }

    return false;
}

void System::setInstanceParam(InstanceId id, u32 index, f32 value) {
    Instance* inst = find(id);
    if (inst && index < 16) inst->instanceParams[index] = value;
}

f32 System::instanceParam(InstanceId id, u32 index) const {
    const Instance* inst = find(id);
    return inst && index < 16 ? inst->instanceParams[index] : 0.0f;
}

void System::activateInsert(InstanceId id, u32 index, bool on) {
    Instance* inst = find(id);
    if (!inst || index + 8 >= 24) return;
    for (SetPlay& sp : inst->sets) {
        for (UserState& u : sp.users) {
            if (u.in->type != index + 8) continue;
            if (on) {
                if (u.state == 0 || u.state == 2 || u.state == 3) u.state = 1;
            } else {
                u.state = 0;
                if (u.in->flags & Insert::kUserStopToMin) {
                    if (auto c = curve(u.in->curveKey)) {
                        u.x = c->minX;
                        u.y = c->evaluate(c->minX);
                    }
                }

                if (u.in->flags & Insert::kUserStopState4) u.state = 4;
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
