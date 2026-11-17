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

// SLibSystemUpdate (source): the scene-mix snapshots and the per-frame update, bus levels, gains, render and the diagnostics.
// Was: system.cpp (the old snd::System source, split by what the member functions do in wave 5.5b):
// lines 1719 to 2442 of the old file.

namespace LyN::Sound {

namespace {

// FUN_005E6650: a fade curve over `duration` seconds at time t; `done` once past its end.
f32 fadeCurve(const LyN::K3D::Curve& c, f32 t, f32 duration, bool& done) {
    f32 x = t;
    if (std::fabs(duration) > 1e-7f) x = (c.maxX - c.minX) * t / duration + c.minX;
    done = c.maxX <= x;
    return c.evaluate(std::clamp(x, c.minX, c.maxX));
}

}  // namespace

// ---- Scene-mix snapshots ----

// 0x5DBED0: fade out with the tag-5 curve over mf_OutTime, or end at once without one; the
// mf_Time timer is re-armed.
void System::stopSnapshot(Snapshot& s) {
    if (s.state == 0 || s.state == 3) return;
    if (!s.mix->fadeOutCurve) {
        s.state = 0;
        return;
    }

    s.state = 3;
    s.t = 0;
    s.timer = s.mix->time;
}

// 0x5DBF40 then 0x5DFB20 per group: the fade in / on / fade out state, a weight (the linear
// gain of the instance's volume plus the fade), and each group's level times the weight added
// to that bus. Overriding groups (0x5DF0B0), non-filter group inserts and per-file overrides
// aren't applied.
void System::updateSnapshot(Instance& inst, Snapshot& s, f32 dt) {
    if (s.state == 0) return;
    if (s.stopRequested) {
        // 0x5D5500, at the start of the instance's update: the stop the last update asked for
        s.stopRequested = false;
        stopSnapshot(s);
        if (s.state == 0) return;
    }

    if (s.timer != 0) {
        s.timer -= dt;
        if (s.timer <= 0) {
            s.timer = 0;
            s.stopRequested = true;  // FUN_005D5560(2) only asks: the stop runs at the next update (0x5D5500)
        }
    }

    const SceneMix& mix = *s.mix;
    bool done = false;
    auto curveMb = [&](u32 key, f32 duration) -> Millibel {
        auto it = curves_.find(key);
        if (!key || it == curves_.end() || !it->second) {
            done = true;
            return 0;
        }
        const f32 y = fadeCurve(*it->second, s.t, duration, done) * 100.0f;
        return 0.0f < y ? i32(y + 0.5f) : i32(y - 0.5f);
    };

    bool ending = false;
    switch (s.state) {
        case 1:
            s.fade = curveMb(mix.fadeInCurve, mix.inTime);
            s.t += dt;
            if (done) s.state = 2;
            break;
        case 2:
            s.t = 0;
            s.fade = 0;
            break;
        case 3:
            s.fade = curveMb(mix.fadeOutCurve, mix.outTime);
            s.t += dt;
            ending = done;
            break;
    }

    // 0x5DBF40: the weight is the linear gain of the instance's level register (+0x24: what the callers added to it
    // this update, a sound field's progression through its bind, 0x6DBDC0, among them) plus its volume (+0x1C), and
    // the fade is added to the register first
    i64 volume = i64(inst.params.volume) + inst.frameVolume + s.fade;
    if (mix.paramVolume.present) {
        // 0x5DBF40 -> 0x5EF6D0, before the weight is taken: tag 19's curve of a game value (Mix.h)
        const auto paramCurve = curve(mix.paramVolume.curveKey);
        volume +=
            stepParamVolume(s.paramVolume, mix.paramVolume, paramCurve.get(), {inst.instanceParams, gameParams_}, dt);
    }

    if (mix.nearFar) {
        // 0x5DBB80, called by 0x5DBF40 before its final weight: the loudest micro's
        // linear near/far distance ramp, converted to mB. There is one FPS micro here.
        const f32 distance = Gear::length(listener_.position - inst.params.position);
        if (distance > mix.near)
            volume += distance < mix.far ? linearToMb((mix.far - distance) / (mix.far - mix.near)) : kSilence;
    }

    s.weight = mbToLinear(clampMb(volume));
    s.weight = mixDucking_.cap(mix, s.weight);  // 0x5D68F0: the instances of one flagged mix weigh 1 at most
    for (const SceneMix::Group& g : mix.groups) {
        if (!g.defined) continue;
        if (mix.excludedFiles && mixFiles_.registerExcluded(mix)) {
            // 0x5DFB20: the snapshot that holds the excluded-file registry keeps its levels apart (+0x2014)
            if (!(g.flags & 1)) exclusionOffsets_[g.id] = clampMb(roundAway(f32(g.level) * s.weight));
        } else if (!(g.flags & 1)) {
            busOffsets_[g.id] += clampMb(roundAway(f32(g.level) * s.weight));
        }

        // 0x5DBF40 writes the snapshot weight into every group insert's +8 before
        // 0x5DFB20 registers it. A higher-priority insert of the same type replaces an
        // active one; an equal-priority insert leaves the first one in place.
        for (const SceneMix::GroupInsert& in : g.inserts) {
            if (in.type == 0 || in.type == 2) {
                groupInserts_.add(in.type, g.id, mix.priority, in.data, s.weight);  // 0x5DFB20
                continue;
            }

            if (in.type != 1 || in.data.empty()) continue;
            auto [it, added] = busLowpasses_.try_emplace(g.id);
            if (added || mix.priority > it->second.priority) it->second = {mix.priority, in.data[0], s.weight};
        }
    }

    if (mix.mixFiles) mixFiles_.add(mix, s.weight);  // 0x5E04B0, after the groups, with the capped weight
    if (ending) s.state = 0;  // FUN_005D5910: ended (its last levels still count this frame)
}

Millibel System::busOffset(u32 group) const {
    auto it = busOffsets_.find(group);
    return it == busOffsets_.end() ? 0 : clampMb(it->second);
}

Millibel System::busLevel(u32 group) const {
    i64 sum = 0;
    u32 id = group;
    for (int depth = 0; depth < 16; depth++) {  // the tree is shallow; guards against cycles
        const SceneMix::Group* g = sceneMix_.find(id);
        if (!g) break;
        sum += g->level;
        if (!busOffsets_.empty()) sum += busOffset(id);
        if (const auto it = exclusionOffsets_.find(id); it != exclusionOffsets_.end()) sum += it->second;
        if (g->output >= 0x80000000u || g->output == g->id) break;
        id = g->output;
    }

    return clampMb(sum);
}

Millibel System::setBusLevel(u32 group, u32 setKey) const {
    // 0x5E0190: a set the registered snapshot excludes reads the buses without that snapshot's levels
    // (the table 0x5DF210 commits at +0x2014); then its file's record from the snapshots' per-file levels
    Millibel base = busLevel(group);
    if (mixFiles_.excludes(setKey) && !exclusionOffsets_.empty()) {
        i64 sum = 0;
        u32 id = group;
        for (int depth = 0; depth < 16; depth++) {
            const SceneMix::Group* g = sceneMix_.find(id);
            if (!g) break;
            sum += g->level + busOffset(id);
            if (g->output >= 0x80000000u || g->output == g->id) break;
            id = g->output;
        }

        base = clampMb(sum);
    }

    return mixFiles_.level(setKey, base);
}

// ---- Per frame ----

void System::applyGains(Instance& inst) {
    for (SetPlay& sp : inst.sets) {
        // +0x3C: the probe's perceived point once it has one (0x5D5CE0)
        const Gear::Vec3 where = soundPosition(inst, sp);
        const Insert* v3 = sp.set ? sp.set->insert(Insert::kVolume3d) : nullptr;
        const Insert* panInsert = sp.set ? sp.set->insert(Insert::kPan) : nullptr;
        const Insert* filter = sp.set ? sp.set->insert(Insert::kFilter) : nullptr;
        const bool is3d = v3 && inst.params.positioned;
        i64 mb = i64(sp.volume) + inst.params.volume + inst.frameVolume + fade(inst, sp) +
                 clampMb(sp.userMb + sp.urgentMb) + pauseFade(sp.levelBits);

        if (sp.set) mb += setBusLevel(sp.set->group, sp.key);

        // 0x5CA040: a group send cannot introduce a slot absent from the set. Override replaces the set send;
        // otherwise their levels add in mB. Slot 0 feeds the room reverb, slot 1 the echo.
        auto auxSend = [&](u32 slot, const AuxBus& bus) -> f32 {
            if (!sp.set || !sp.set->auxSends[slot].present) return 0.0f;
            const auto group = bus.groupSend(sceneMix_, sp.set->group);
            const auto& source = sp.set->auxSends[slot];
            auto sendLevel = [&](const auto& send) {
                if (!(send.flags & 4) || !inst.params.positioned) return send.level;
                const auto c = curve(send.curveKey);
                if (!c) return send.level;
                // 0x5C9F10 / 0x5E10A0: loudest micro's distance curve, in dB.
                const f32 distance = Gear::length(where - listener_.position);
                return roundAway(c->evaluate(std::clamp(distance, c->minX, c->maxX)) * 100.0f);
            };
            const i64 level =
                (group.present && (group.flags & 1) ? sendLevel(group)
                                                    : i64(sendLevel(source)) + (group.present ? group.level : 0)) +
                sp.userSendMb[slot];
            return mbToLinear(clampMb(level));
        };

        const f32 wetSend = auxSend(0, reverbBus_);
        const f32 echoSend = auxSend(1, echoBus_);
        sp.wetSend = wetSend;
        sp.echoSend = echoSend;
        if (is3d) {
            // 0x5F3830: the per-axis curves of a version-3 insert (resource +0x14..), when its keys name one
            std::array<const LyN::K3D::Curve*, 3> axisCurves{};
            std::array<std::shared_ptr<const LyN::K3D::Curve>, 3> held;
            for (u32 axis = 0; axis < 3; axis++) {
                if (!v3->volume3d.curves[axis]) continue;
                held[axis] = curve(v3->volume3d.curves[axis]);
                axisCurves[axis] = held[axis].get();
            }

            // 0x5F3DC0: the set's bus's type-2 group insert scales the distances (0x5E0430 finds it)
            Volume3dScale scale;
            bool scaled = false;
            if (sp.set) {
                if (const ActiveGroupInsert* g = groupInserts_.resolve(2, sp.set->group, sceneMix_)) {
                    scale = {g->values[0], g->values[1], g->values[2], g->values[3], g->weight};
                    scaled = true;
                }
            }

            mb += attenuation(v3->volume3d, where, inst.params.axes, listener_.position, config_.rolloff, axisCurves,
                              scaled ? &scale : nullptr);
        }

        const bool matrixPan = panInsert != nullptr;

        // 0x5F26E0: the set's bus's type-0 group insert moves the pan bounds
        PanBoundsOverride panOverride;
        bool panOverridden = false;
        if (matrixPan && sp.set) {
            if (const ActiveGroupInsert* g = groupInserts_.resolve(0, sp.set->group, sceneMix_)) {
                panOverride = {g->values, g->weight};
                panOverridden = true;
            }
        }

        const auto positioned =
            matrixPan && inst.params.positioned
                ? positionedPan(panInsert->pan, panInsert->flags, where, listener_.position, listener_.forward,
                                listener_.up, panThresholds_, v3 ? &v3->volume3d : nullptr, inst.params.axes,
                                panOverridden ? &panOverride : nullptr)
                : std::array<PanPair, 8>{};
        u32 lowpass = 20000, highpass = 0;

        if (filter) {
            // 0x5F52A0: the nested filter's mode 0 uses the low cutoff, 1 the high
            // cutoff, 2 both. Curves are evaluated at source-micro distance; with our
            // single listener the executable's weighted mean over micros is that value.
            const u32 mode = filter->version >= 4 ? filter->filterFrequencies[0] : 0;
            auto cutoff = [&](u32 base, u32 curveKey) -> u32 {
                if (!curveKey || !inst.params.positioned) return base;
                const auto c = curve(curveKey);
                if (!c) return base;
                const f32 distance = std::max(0.01f, Gear::length(where - listener_.position));
                return u32(std::clamp(roundAway(c->evaluate(std::clamp(distance, c->minX, c->maxX))), 0, 20000));
            };
            if (mode == 0 || mode == 2) lowpass = cutoff(filter->lowFrequencyCut, filter->curveKey);
            if (mode == 1 || mode == 2) highpass = cutoff(filter->filterFrequencies[2], filter->highCurveKey);
        }

        if (filter && (filter->insertFlag & 0x80000000u) && inst.params.positioned && occlusion_) {
            if (const u32 fieldHz = occlusion_(where)) {
                // 0x5F52A0: the callback's value is clamped to the insert's floor and 20 kHz,
                // then the lowest of it and the set's own low-frequency cut wins.
                lowpass = std::min(lowpass, std::clamp(fieldHz, filter->occlusionFrequency, 20000u));
            }
        }

        if (filter && sp.propagationRegistered) {
            // 0x5F5250 opts this set into propagation; 0x5F52A0 -> 0x5CF1F0 reads its probe's +0x1D0,
            // 0 until the probe's first result (no limit then), clamped to the filter insert's floor,
            // then the lesser cutoff wins. The insert instance's +0xC (-10000 at the start, a quarter
            // each update once the cutoff exists, update()) goes into the level register all the while.
            if (sp.propagation.cutoff != 0)
                lowpass = std::min(lowpass, std::clamp(sp.propagation.cutoff, filter->occlusionFrequency, 20000u));
            mb += sp.propagationMb;
        }

        if (sp.set && sp.set->insert(Insert::kMicAngle)) {
            // The micros' angle insert (0x5F6450, its update event): a level on the micro and a cutoff
            Millibel angleLevel = 0;
            u32 angleCutoff = 0;
            if (microAngle(*sp.set, inst.params.positioned ? where : Gear::Vec3{}, angleLevel, angleCutoff)) {
                mb += angleLevel;
                lowpass = std::min(lowpass, angleCutoff);
            }
        }

        // The user inserts' cutoffs (0x5CB710 into +0x30 / +0x34): the lowest low-pass and the
        // highest high-pass win (0x5F52A0); a zombie's helmet (instance parameter 10) muffles its
        // voice this way (docs/formats/sound.md, User inserts)
        lowpass = std::min(lowpass, sp.userLowCut);
        highpass = std::max(highpass, sp.userHighCut);
        if (filter && sp.set) {
            // 0x5DF210 resolves a bus's active insert through its parent buses. The
            // type-1 insert is a low-pass target: 0x5F52A0 interpolates the set's
            // final cutoff toward that target using the snapshot's linear weight.
            u32 group = sp.set->group;
            sp.preBusLowpass = lowpass;
            sp.busInsertHz = 0;
            for (int depth = 0; depth < 16; depth++) {
                if (const auto it = busLowpasses_.find(group); it != busLowpasses_.end()) {
                    sp.busInsertHz = it->second.frequency;
                    sp.busInsertWeight = it->second.weight;
                    lowpass = u32(std::clamp(
                        roundAway(f32(lowpass) + (f32(it->second.frequency) - f32(lowpass)) * it->second.weight), 0,
                        20000));

                    break;
                }

                const SceneMix::Group* parent = sceneMix_.find(group);
                if (!parent || parent->output >= 0x80000000u || parent->output == group) break;
                group = parent->output;
            }
        }

        for (Track& t : sp.tracks) {
            const auto pan = !matrixPan ? std::array<PanPair, 8>{}
                             : inst.params.positioned
                                 ? positioned
                                 : unpositionedPan(panInsert->pan, panInsert->flags, t.channels, sp.panDraws);
            const Millibel common = clampMb(mb + t.fileVolume);
            t.level = kSilence;
            std::vector<f32> matrix(size_t(t.channels) * 2, 0.0f);
            for (u32 c = 0; c < t.channels; c++) {
                const Millibel channel = clampMb(common + (c < sp.userChannelMb.size() ? sp.userChannelMb[c] : 0));
                t.level = std::max(t.level, channel);
                const f32 g = sp.emulated ? 0.0f : mbToLinear(channel);

                // A user insert's pan coordinate (target 3) on a set with no pan insert: every shipped set that has
                // one is such a set (the pan insert's own values would win over it)
                const std::optional<f32> userPan =
                    c < sp.userPanChannel.size() && sp.userPanChannel[c] ? sp.userPanChannel[c] : sp.userPanAll;
                if (!panInsert && userPan) {
                    const PanPair pair = panFromCoordinate(*userPan);
                    matrix[size_t(c) * 2] = g * pair.left;
                    matrix[size_t(c) * 2 + 1] = g * pair.right;
                } else if (matrixPan && c < pan.size()) {
                    matrix[size_t(c) * 2] = g * pan[c].left;
                    matrix[size_t(c) * 2 + 1] = g * pan[c].right;
                } else if (t.channels == 1) {
                    matrix[0] = matrix[1] = g;
                } else {
                    matrix[size_t(c) * 2 + (c & 1)] = g;
                }
            }

            mixer_.setMatrix(t.voice, matrix);
            t.left = matrix.size() >= 2 ? matrix[0] : 0.0f;
            t.right = matrix.size() >= 2 ? matrix[1] : 0.0f;
            mixer_.setPitch(t.voice, sp.pitch);

            // 0x5D5390 writes the pitched integer frequency to the instance's +0x128,
            // which limitation 3 compares on the next admission (0x5C8F60).
            t.rate = u32(roundAway(f32(t.formatRate) * std::clamp(sp.pitch, 0.001f, 20.0f)));
            mixer_.setFilter(t.voice, f32(lowpass), f32(highpass), config_.filterResonanceFactor);
            t.lowpass = lowpass;
            t.highpass = highpass;
            mixer_.setReverbSend(t.voice, mbToLinear(t.level) * wetSend);
            mixer_.setEchoSend(t.voice, mbToLinear(t.level) * echoSend);
        }
    }
}

void System::update(f32 dt, f32 wallDt) {
    dt_ = dt;
    wallDt_ = wallDt < 0 ? dt : wallDt;

    // 0x5E0880: the micro's velocity from its position, held to SND_MicAccMax per second of change
    {
        const f32 limit = dt * config_.micAccMax;
        const f32 inverse = dt > 0 ? 1.0f / dt : 0.0f;
        auto follow = [&](f32 position, f32 last, f32 velocity) {
            const f32 raw = (position - last) * inverse;
            return std::min(std::max(raw, velocity - limit), velocity + limit);
        };

        micVelocity_ = {follow(listener_.position.x, micLastPosition_.x, micVelocity_.x),
                        follow(listener_.position.y, micLastPosition_.y, micVelocity_.y),
                        follow(listener_.position.z, micLastPosition_.z, micVelocity_.z)};
        micLastPosition_ = listener_.position;
    }

    // 0x5C1EC0 runs the propagation update (0x5CD310: every probe takes its state) before the instances'
    // update (0x5C24E0), which starts a deferred instance and runs the filters (0x5F52A0): a voice's probe
    // has its first step on the update after the one its filter insert registered it in, and a voice
    // started by the gamecode before this call has it on this one
    propagationUpdate(dt);

    // 0x5C24E0's start requests: a deferred instance (play flag 0x20) starts on an update after its
    // play, the first its start delay (+0xD0) is over at; a held one (pause flags) waits
    for (auto& ip : instances_) {
        Instance& inst = *ip;
        if (!inst.pending || inst.ended) continue;
        const bool held =
            std::any_of(inst.sets.begin(), inst.sets.end(), [](const SetPlay& sp) { return sp.pauseFlags != 0; }) ||
            std::any_of(inst.snapshots.begin(), inst.snapshots.end(),
                        [](const Snapshot& s) { return s.pauseFlags != 0; });

        if (held) continue;
        if (inst.startDelay > 1e-7f) {
            inst.startDelay -= wallDt_;  // (a wall-clock time, 0x5D5820 against 0x462670)
            continue;
        }

        inst.startDelay = 0;
        startInstance(inst);
    }

    // Snapshots first, so every voice this frame hears the buses they set.
    busOffsets_.clear();
    exclusionOffsets_.clear();
    mixDucking_.begin();
    mixFiles_.begin();
    groupInserts_.begin();
    reverbBus_.begin(sceneMix_);
    echoBus_.begin(sceneMix_);
    busLowpasses_.clear();
    for (auto& ip : instances_) {
        if (ip->ended || ip->pending) continue;
        for (Snapshot& s : ip->snapshots) {
            if (s.pauseFlags) continue;  // held (0x5C24E0 skips it): no update, no contribution
            updateSnapshot(*ip, s, dt);
            if (!s.mix || s.state == 0 || s.weight <= 0) continue;
            reverbBus_.contribute(*s.mix, s.weight);
            echoBus_.contribute(*s.mix, s.weight);
        }
    }

    const auto auxCurve = [this](u32 key) { return key ? curve(key) : nullptr; };
    mixer_.setReverb(reverbBus_.update(dt, sceneMix_, auxCurve));
    echoBus_.update(dt, sceneMix_, auxCurve);
    mixer_.setEcho(echoBus_.echo());
    for (auto& ip : instances_) {
        Instance& inst = *ip;
        if (inst.ended) continue;
        if (inst.pending) {  // not started yet (its delay): nothing plays, and its +0x24 isn't kept
            inst.frameVolume = 0;
            continue;
        }

        // 0x5C24E0 updates only the instances without pause flags (+0x18): held, an instance whose
        // live sets and snapshots are all held isn't (one with none left still ends below)
        const bool anyHeld = std::any_of(inst.sets.begin(), inst.sets.end(),
                                         [](const SetPlay& sp) { return sp.pauseFlags != 0 && !sp.finished; }) ||
                             std::any_of(inst.snapshots.begin(), inst.snapshots.end(),
                                         [](const Snapshot& s) { return s.pauseFlags != 0 && s.state != 0; });
        const bool held = anyHeld &&
                          std::all_of(inst.sets.begin(), inst.sets.end(),
                                      [](const SetPlay& sp) { return sp.pauseFlags != 0 || sp.finished; }) &&
                          std::all_of(inst.snapshots.begin(), inst.snapshots.end(),
                                      [](const Snapshot& s) { return s.pauseFlags != 0 || s.state == 0; });

        if (held) {
            inst.frameVolume = 0;  // [I] SLib doesn't commit a held instance's +0x24 (its callers don't add then)
            continue;
        }

        inst.age += dt;
        if (inst.hole.playing) {
            // 0x5DB840: the hole's time by the frame time (+0x182C); without the loop flag it's over
            // at its duration
            inst.hole.t += dt;
            if (!inst.hole.loop && inst.hole.duration <= inst.hole.t) {
                inst.hole.t = inst.hole.duration;
                inst.hole.playing = false;
            }
        }

        // 0x5D5CE0 (SLib +0x1830 taken as 1 / frame time), per set instance, from the place it has (its probe's perceived
        // point once it has one).
        for (SetPlay& sp : inst.sets) {
            const Gear::Vec3 where = soundPosition(inst, sp);
            if (sp.hasLastPosition && dt > 0) {
                sp.velocity = (where - sp.lastPosition) * (1.0f / dt);
            } else {
                sp.velocity = {};
                sp.hasLastPosition = true;
            }

            sp.lastPosition = where;
        }

        if (inst.params.positioned)
            for (SetPlay& sp : inst.sets) {
                if (sp.finished || !sp.propagationRegistered) continue;

                // 0x5F52A0, once the probe has a cutoff (its step is above, 0x5CD310 runs first): the
                // insert instance's +0xC >>= 2 (an arithmetic shift: -10000, -2500, -625, -157, -40,
                // -10, -3, then -1 for good), then the level register adds it
                if (sp.propagation.cutoff != 0 && sp.propagationMb != 0) sp.propagationMb >>= 2;
            }
        if (inst.stopping && !inst.sets.empty()) {
            inst.stopAge += dt;
            if (inst.stopAge >= inst.stopDuration) {
                for (SetPlay& sp : inst.sets) {
                    // A sorted sequence's outro plays to its end without a fade-out; with one it ends
                    // with the fade (the insert's end, 0x5F4D00 -> 0x5C7900)
                    if (sp.seqStopping && inst.stopDuration <= 0) continue;
                    for (Track& t : sp.tracks) mixer_.stop(t.voice);
                    sp.finished = true;
                }
            }
        }

        bool any = false;
        for (SetPlay& sp : inst.sets) {
            if (sp.finished) continue;
            if (sp.pauseFlags) {  // held
                any = true;
                continue;
            }

            if (sp.set && sp.set->group < kGroupStates) ++groupCounts_[sp.set->group];  // 0x5C8A20's +0x2E94 count
            if (sp.groupStopping) {
                sp.groupStopAge += dt;
                if (sp.groupStopAge >= sp.groupStopDuration) {
                    for (const Track& t : sp.tracks) mixer_.stop(t.voice);
                    sp.finished = true;
                    continue;
                }
            }

            chainFeed(sp);  // a chain's queue, a few files ahead (0x5E2A90, 0x5E39B0)
            virtualise(sp);  // 0x5C8CC0, from the levels of the last update
            urgentUpdate(sp);  // 0x5C8A20's end
            if (sp.finished) continue;
            bool playing = false;
            for (const Track& t : sp.tracks) playing |= mixer_.playing(t.voice);
            if (!playing && sp.seqStopping && sp.sequence) {
                // A stopped sequence: its file over (0x5E3E60 / 0x5E41F0 in state 3 -> 0x5E3CB0 / 0x5E40D0)
                if (sp.wait > 0) {
                    sp.wait -= dt;
                } else if (!sequenceStopNext(sp)) {
                    sp.finished = true;
                }
            } else if (!playing) {
                if (sp.sequence && !inst.stopping && !sp.groupStopping) {
                    if (sp.wait > 0) {
                        sp.wait -= dt;
                    } else {
                        sequenceAdvance(sp);
                    }
                } else {
                    sp.finished = true;  // (a chain: its queue played to the end)
                }
            }

            if (!sp.finished) updateUsers(inst, sp, 1);
            any |= !sp.finished;
        }

        for (Instance::MultiGroup& group : inst.multiGroups) {
            if (group.stopSent) continue;
            bool firstAlive = false;
            for (size_t i = group.setBegin; i < group.firstSetEnd; ++i) firstAlive |= !inst.sets[i].finished;
            for (size_t i = group.snapshotBegin; i < group.firstSnapshotEnd; ++i)
                firstAlive |= inst.snapshots[i].state != 0;
            if (firstAlive) continue;
            group.stopSent = true;

            // 0x5DB2F0 calls 0x5D5560(2) on each child.  Sets receive
            // their stop inserts, while snapshots take 0x5DBED0's fade-out.
            for (size_t i = group.setBegin; i < group.setEnd; ++i) {
                SetPlay& sp = inst.sets[i];
                if (sp.finished || sp.groupStopping) continue;
                updateUsers(inst, sp, 2);
                const bool played = modeStop(sp);  // a sequence or a chain goes on by its stop (0x5C85F0)
                sp.groupStopping = true;
                if (sp.set) {
                    if (const Insert* fo = sp.set->insert(Insert::kFadeOut)) sp.groupStopDuration = fo->duration;
                }

                if (played && sp.groupStopDuration <= 0) {
                    sp.groupStopping = false;
                } else if (sp.groupStopDuration <= 0) {
                    for (const Track& t : sp.tracks) mixer_.stop(t.voice);
                    sp.finished = true;
                }
            }

            for (size_t i = group.snapshotBegin; i < group.snapshotEnd; ++i) stopSnapshot(inst.snapshots[i]);
        }

        any = std::any_of(inst.sets.begin(), inst.sets.end(), [](const SetPlay& sp) { return !sp.finished; });
        if (!any && !inst.snapshotsAlive() && !inst.hole.playing) {
            inst.ended = true;
            continue;
        }

        applyGains(inst);

        // 0x5D5390's commit: +0x128 = +0x1C + +0x24, then +0x24 cleared
        if (!inst.sets.empty())
            inst.committed = clampMb(i64(inst.sets.front().volume) + inst.params.volume + inst.frameVolume +
                                     clampMb(inst.sets.front().userMb + inst.sets.front().urgentMb));
        inst.frameVolume = 0;
    }

    for (auto& inst : instances_)
        for (SetPlay& sp : inst->sets)
            if (sp.finished || inst->ended) {
                signalsEnd(sp);

                // 0x5C72C9 / 0x5C74E8 -> 0x5D0630: the instance's probe goes, a keyed one is let go of
                probeRelease(sp);
            }
    instances_.erase(std::remove_if(instances_.begin(), instances_.end(), [](const auto& i) { return i->ended; }),
                     instances_.end());
    commitGroupStates();
    pauseStep(dt);  // 0x5C1EC0's 0x5C4440, after the lists' updates
}

// 0x5DF210's tail: each group's count is added to every group above it (the groups in the scene mix's order, so
// a parent listed after its child counts the child twice: only zero or not is read), then this update's counts
// become the committed ones the sound kits read and the next update's start from zero
void System::commitGroupStates() {
    for (const SceneMix::Group& g : sceneMix_.groups) {
        if (!g.defined || g.id >= kGroupStates || groupCounts_[g.id] == 0) continue;
        u32 parent = g.output;
        for (int depth = 0; parent < kGroupStates && depth < int(kGroupStates); depth++) {
            groupCounts_[parent] = u16(groupCounts_[parent] + groupCounts_[g.id]);
            const SceneMix::Group* above = sceneMix_.find(parent);
            if (!above) break;
            parent = above->output;
        }
    }

    groupState_ = groupCounts_;
    groupCounts_.fill(0);
}

bool System::customLimitHolds(u32 kitKey, u16 playCount, u16 playLimit) {
    u32 total = playCount;
    if (const auto it = customLimits_.find(kitKey); it != customLimits_.end()) total += it->second;  // 0x00B7E870

    // 0x6E1690's register
    customLimits_[kitKey] = total;
    return total <= playLimit;
}

void System::render(f32* out, u32 frames) {
    if (!background_) streamer_.flush();
    mixer_.render(out, frames);
}

std::string System::describe(InstanceId id) const {
    const Instance* inst = find(id);
    if (!inst) return "";
    std::string s;
    for (const SetPlay& sp : inst->sets) {
        if (!sp.admitted && !inst->pending) continue;  // (a deferred play names its sets before its start admits them)
        if (!s.empty()) s += ", ";
        s += lib_.nameOf(sp.key);
        if (sp.set) s += Gear::format(" (%d mB, bus %u)", sp.volume, sp.set->group);
    }

    for (const Snapshot& snap : inst->snapshots) {
        if (!s.empty()) s += ", ";
        s += "snapshot " + lib_.nameOf(snap.key);
    }

    return s;
}

std::vector<System::InstanceId> System::liveInstances() const {
    std::vector<InstanceId> out;
    for (const auto& ip : instances_)
        if (!ip->ended) out.push_back(ip->id);
    return out;
}

std::vector<System::VoiceInfo> System::voices(InstanceId id) const {
    std::vector<VoiceInfo> out;
    const Instance* inst = find(id);
    if (!inst) return out;

    for (const SetPlay& sp : inst->sets) {
        if (!sp.admitted) continue;
        for (const Track& t : sp.tracks) {
            VoiceInfo v;
            v.setKey = sp.key;
            v.waveKey = t.waveKey;
            v.bus = sp.set ? sp.set->group : 0;
            v.level = t.level;
            v.userVolume = clampMb(sp.userMb);
            v.pitch = sp.pitch;
            v.lowpass = t.lowpass;
            v.highpass = t.highpass;
            v.userLowCut = sp.userLowCut;
            v.left = t.left;
            v.right = t.right;
            v.wetSend = sp.wetSend;
            v.echoSend = sp.echoSend;
            if (sp.propagationRegistered) {
                v.probed = true;
                v.keyed = sp.propagation.keyObject != nullptr;
                v.blocked = sp.propagation.blocked;
                v.probeCutoff = sp.propagation.cutoff;
                v.probeState = sp.propagation.state;
                v.probeMute = sp.propagationMb;
                v.probeListener = sp.propagation.listener;
                v.probeSource = sp.propagation.source;
            }

            v.preBusLowpass = sp.preBusLowpass;
            v.busInsertHz = sp.busInsertHz;
            v.busInsertWeight = sp.busInsertWeight;
            out.push_back(v);
        }
    }

    for (const Snapshot& snap : inst->snapshots) {
        if (snap.state == 0) continue;
        VoiceInfo v;
        v.setKey = snap.key;
        v.snapshot = true;
        v.weight = snap.weight;
        v.level = snap.fade;
        out.push_back(v);
    }

    return out;
}

}  // namespace LyN::Sound
