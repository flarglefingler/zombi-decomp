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

// SLibSystemUpdate (source): the sound system's frame: what the scene-mix snapshots do to the buses, the update of
// every playing instance, the gains it gives each voice, and the views of the result. The groups, in file order:
//   stopSnapshot, updateSnapshot          a snapshot's fade state and its levels onto the buses (0x5DBED0, 0x5DBF40)
//   busOffset, busLevel, setBusLevel      a bus's level: its own, the snapshots' and its parents' (0x5DF210, 0x5E0190)
//   applyGains                            one instance's gains for its voices: level, 3D, pan, aux sends and filters
//                                         (mirrors the voice part of the set instance's update 0x5D5390, with the
//                                         filter insert's 0x5F52A0); long, kept whole
//   update                                the frame: the micro, the snapshots, the instances (mirrors SLib's update
//                                         0x5C1EC0 and the instances' update 0x5C24E0); long, kept whole
//   commitGroupStates, customLimitHolds   the group counts the kits read, the custom play limits
//   render, describe, liveInstances, voices   the output, and the views the logs and tools take
// Was: system.cpp (the old snd::System source, split by what the member functions do in wave 5.5b):
// lines 1719 to 2442 of the old file.

namespace LyN::Sound {

namespace {

// ---- A snapshot's state (Snapshot::state, +0x150) ----
constexpr int kSnapshotStateEnded = 0;
constexpr int kSnapshotStateFadingIn = 1;
constexpr int kSnapshotStateOn = 2;
constexpr int kSnapshotStateFadingOut = 3;

// ---- The scene mix's groups and their inserts ----
constexpr u32 kGroupOutputDevice = 0x80000000u;  // an output id from here up is the device (SceneMix::Group::output)
constexpr u32 kGroupLevelOverrides = 1;          // Group::flags bit 0: the level overrides (0x5DF0B0), not added
constexpr int kBusTreeDepthLimit = 16;           // the bus tree is shallow; the climbs guard against cycles

// The group insert types (the type word of 0x5DFB20's call)
constexpr u32 kGroupInsertPanBounds = GroupInserts::kTypePanBounds;          // 0x5F26E0
constexpr u32 kGroupInsertLowPass = GroupInserts::kTypeLowPassCutoff;        // 0x5F52A0
constexpr u32 kGroupInsertVolume3dScale = GroupInserts::kTypeVolume3dScale;  // 0x5F3830

// ---- Aux sends (0x5CA040) ----
constexpr u32 kAuxSendOverrides = 1;      // [I] flags bit 0 of a group's send: it replaces the set's send
constexpr u32 kAuxSendDistanceCurve = 4;  // [I] flags bit 2 of a send: its level follows a distance curve (0x5C9F10)
constexpr u32 kAuxSlotReverb = 0;         // slot 0 feeds the room reverb
constexpr u32 kAuxSlotEcho = 1;           // slot 1 feeds the echo

// ---- The filter insert (type 24, 0x5F52A0) ----
constexpr u32 kFilterOpenHz = 20000;               // the low-pass fully open: 20 kHz
constexpr u32 kFilterVersionWithMode = 4;          // from this version the insert's first word is its mode
constexpr u32 kFilterModeLowPass = 0;              // mode 0 uses the low cutoff
constexpr u32 kFilterModeHighPass = 1;             // mode 1 the high cutoff
constexpr u32 kFilterModeBoth = 2;                 // mode 2 both
constexpr u32 kFilterOcclusionFlag = 0x80000000u;  // [I] insertFlag bit 31: the occlusion callback sets a cutoff
constexpr f32 kFilterMinDistance = 0.01f;          // the distance a cutoff curve is read at is never nearer

// ---- Levels and pitch ----
constexpr f32 kMillibelPerDecibel = 100.0f;  // curves give dB, the level register counts mB
constexpr f32 kPitchFactorMin = 0.001f;      // the pitch factor's clamp (0x5D5390's frequency)
constexpr f32 kPitchFactorMax = 20.0f;       //   (the same clamp, upper end)

// FUN_005E6650: a fade curve over `duration` seconds at time t; `done` once past its end.
f32 fadeCurve(const LyN::K3D::Curve& curve, f32 t, f32 duration, bool& done) {
    f32 x = t;

    if (std::fabs(duration) > 1e-7f) x = (curve.maxX - curve.minX) * t / duration + curve.minX;

    done = curve.maxX <= x;

    return curve.evaluate(std::clamp(x, curve.minX, curve.maxX));
}

}  // namespace

// ---- Scene-mix snapshots ----

// 0x5DBED0: fade out with the tag-5 curve over mf_OutTime, or end at once without one; the
// mf_Time timer is re-armed.
void System::stopSnapshot(Snapshot& snapshot) {
    if (snapshot.state == kSnapshotStateEnded || snapshot.state == kSnapshotStateFadingOut) return;

    if (!snapshot.mix->fadeOutCurve) {
        snapshot.state = kSnapshotStateEnded;
        return;
    }

    snapshot.state = kSnapshotStateFadingOut;
    snapshot.t = 0;
    snapshot.timer = snapshot.mix->time;
}

// 0x5DBF40 then 0x5DFB20 per group: the fade in / on / fade out state, a weight (the linear
// gain of the instance's volume plus the fade), and each group's level times the weight added
// to that bus. Overriding groups (0x5DF0B0), non-filter group inserts and per-file overrides
// aren't applied.
void System::updateSnapshot(Instance& inst, Snapshot& snapshot, f32 dt) {
    if (snapshot.state == kSnapshotStateEnded) return;

    if (snapshot.stopRequested) {
        // 0x5D5500, at the start of the instance's update: the stop the last update asked for
        snapshot.stopRequested = false;
        stopSnapshot(snapshot);

        if (snapshot.state == kSnapshotStateEnded) return;
    }

    if (snapshot.timer != 0) {
        snapshot.timer -= dt;

        if (snapshot.timer <= 0) {
            snapshot.timer = 0;
            snapshot.stopRequested = true;  // FUN_005D5560(2) only asks: the stop runs at the next update (0x5D5500)
        }
    }

    const SceneMix& mix = *snapshot.mix;
    bool done = false;

    auto curveMb = [&](u32 key, f32 duration) -> Millibel {
        auto curveIt = curves_.find(key);

        if (!key || curveIt == curves_.end() || !curveIt->second) {
            done = true;
            return 0;
        }

        const f32 y = fadeCurve(*curveIt->second, snapshot.t, duration, done) * kMillibelPerDecibel;

        // roundAway(y) is the same rounding but compiles to other instructions here
        return 0.0f < y ? i32(y + 0.5f) : i32(y - 0.5f);
    };

    bool ending = false;

    switch (snapshot.state) {
        case kSnapshotStateFadingIn:
            snapshot.fade = curveMb(mix.fadeInCurve, mix.inTime);
            snapshot.t += dt;

            if (done) snapshot.state = kSnapshotStateOn;

            break;
        case kSnapshotStateOn:
            snapshot.t = 0;
            snapshot.fade = 0;
            break;
        case kSnapshotStateFadingOut:
            snapshot.fade = curveMb(mix.fadeOutCurve, mix.outTime);
            snapshot.t += dt;
            ending = done;
            break;
    }

    // 0x5DBF40: the weight is the linear gain of the instance's level register (+0x24: what the callers added to it
    // this update, a sound field's progression through its bind, 0x6DBDC0, among them) plus its volume (+0x1C), and
    // the fade is added to the register first
    i64 volume = i64(inst.params.volume) + inst.frameVolume + snapshot.fade;

    if (mix.paramVolume.present) {
        // 0x5DBF40 -> 0x5EF6D0, before the weight is taken: tag 19's curve of a game value (Mix.h)
        const auto paramCurve = curve(mix.paramVolume.curveKey);

        volume += stepParamVolume(snapshot.paramVolume, mix.paramVolume, paramCurve.get(),
                                  {inst.instanceParams, gameParams_}, dt);
    }

    if (mix.nearFar) {
        // 0x5DBB80, called by 0x5DBF40 before its final weight: the loudest micro's
        // linear near/far distance ramp, converted to mB. There is one FPS micro here.
        const f32 distance = Gear::length(listener_.position - inst.params.position);

        if (distance > mix.near)
            volume += distance < mix.far ? linearToMb((mix.far - distance) / (mix.far - mix.near)) : kSilence;
    }

    snapshot.weight = mbToLinear(clampMb(volume));

    // 0x5D68F0: the instances of one flagged mix weigh 1 at most
    snapshot.weight = mixDucking_.cap(mix, snapshot.weight);

    for (const SceneMix::Group& group : mix.groups) {
        if (!group.defined) continue;

        if (mix.excludedFiles && mixFiles_.registerExcluded(mix)) {
            // 0x5DFB20: the snapshot that holds the excluded-file registry keeps its levels apart (+0x2014)
            if (!(group.flags & kGroupLevelOverrides))
                exclusionOffsets_[group.id] = clampMb(roundAway(f32(group.level) * snapshot.weight));
        } else if (!(group.flags & kGroupLevelOverrides)) {
            busOffsets_[group.id] += clampMb(roundAway(f32(group.level) * snapshot.weight));
        }

        // 0x5DBF40 writes the snapshot weight into every group insert's +8 before
        // 0x5DFB20 registers it. A higher-priority insert of the same type replaces an
        // active one; an equal-priority insert leaves the first one in place.
        for (const SceneMix::GroupInsert& groupInsert : group.inserts) {
            if (groupInsert.type == kGroupInsertPanBounds || groupInsert.type == kGroupInsertVolume3dScale) {
                groupInserts_.add(groupInsert.type, group.id, mix.priority, groupInsert.data,
                                  snapshot.weight);  // 0x5DFB20
                continue;
            }

            if (groupInsert.type != kGroupInsertLowPass || groupInsert.data.empty()) continue;

            auto [busLowpass, added] = busLowpasses_.try_emplace(group.id);

            if (added || mix.priority > busLowpass->second.priority)
                busLowpass->second = {mix.priority, groupInsert.data[0], snapshot.weight};
        }
    }

    if (mix.mixFiles) mixFiles_.add(mix, snapshot.weight);  // 0x5E04B0, after the groups, with the capped weight

    if (ending) snapshot.state = kSnapshotStateEnded;  // FUN_005D5910: ended (its last levels still count this frame)
}

Millibel System::busOffset(u32 group) const {
    auto offsetIt = busOffsets_.find(group);

    return offsetIt == busOffsets_.end() ? 0 : clampMb(offsetIt->second);
}

System::AuxState System::auxState() const {
    const EchoSettings echo = echoBus_.echo();

    return {lastReverb_.enabled, lastReverb_.wetGain, lastReverb_.decaySec, echo.enabled, echo.wetGain};
}

Millibel System::busLevel(u32 group) const {
    i64 sum = 0;
    u32 id = group;

    for (int depth = 0; depth < kBusTreeDepthLimit; depth++) {  // the tree is shallow; guards against cycles
        const SceneMix::Group* sceneGroup = sceneMix_.find(id);
        if (!sceneGroup) break;

        sum += sceneGroup->level;

        if (!busOffsets_.empty()) sum += busOffset(id);

        if (const auto exclusionIt = exclusionOffsets_.find(id); exclusionIt != exclusionOffsets_.end())
            sum += exclusionIt->second;

        if (sceneGroup->output >= kGroupOutputDevice || sceneGroup->output == sceneGroup->id) break;

        id = sceneGroup->output;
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

        for (int depth = 0; depth < kBusTreeDepthLimit; depth++) {
            const SceneMix::Group* sceneGroup = sceneMix_.find(id);
            if (!sceneGroup) break;

            sum += sceneGroup->level + busOffset(id);

            if (sceneGroup->output >= kGroupOutputDevice || sceneGroup->output == sceneGroup->id) break;

            id = sceneGroup->output;
        }

        base = clampMb(sum);
    }

    return mixFiles_.level(setKey, base);
}

// ---- Per frame ----

// One instance's gains for its voices, per set: the level register in mB (the volumes, the fades, the snapshots'
// buses, the 3D attenuation, the propagation and the micros' angle), the pan matrix per track, the aux sends and the
// filter's two cutoffs. Mirrors the voice part of the set instance's update 0x5D5390 and the filter insert's
// 0x5F52A0; long, and kept whole as the one routine.
void System::applyGains(Instance& inst) {
    for (SetPlay& sp : inst.sets) {
        // +0x3C: the probe's perceived point once it has one (0x5D5CE0)
        const Gear::Vec3 where = soundPosition(inst, sp);
        const Insert* volume3dInsert = sp.set ? sp.set->insert(Insert::kVolume3d) : nullptr;
        const Insert* panInsert = sp.set ? sp.set->insert(Insert::kPan) : nullptr;
        // Ours (co-op, falloffSet): another player's body's set, made for the listener, heard by another set's distance
        if (inst.falloff && !volume3dInsert) {
            volume3dInsert = inst.falloff->insert(Insert::kVolume3d);
            panInsert = inst.falloff->insert(Insert::kPan);
        }
        const Insert* filter = sp.set ? sp.set->insert(Insert::kFilter) : nullptr;
        const bool is3d = volume3dInsert && inst.params.positioned;
        i64 levelMb = i64(sp.volume) + inst.params.volume + inst.frameVolume + fade(inst, sp) +
                      clampMb(sp.userMb + sp.urgentMb) + pauseFade(sp.levelBits);

        if (sp.set) levelMb += setBusLevel(sp.set->group, sp.key);

        // 0x5CA040: a group send cannot introduce a slot absent from the set. Override replaces the set send;
        // otherwise their levels add in mB. Slot 0 feeds the room reverb, slot 1 the echo.
        auto auxSend = [&](u32 slot, const AuxBus& bus) -> f32 {
            if (!sp.set || !sp.set->auxSends[slot].present) return 0.0f;

            const auto groupSend = bus.groupSend(sceneMix_, sp.set->group);
            const auto& setSend = sp.set->auxSends[slot];

            auto sendLevel = [&](const auto& send) {
                if (!(send.flags & kAuxSendDistanceCurve) || !inst.params.positioned) return send.level;

                const auto distanceCurve = curve(send.curveKey);
                if (!distanceCurve) return send.level;

                // 0x5C9F10 / 0x5E10A0: loudest micro's distance curve, in dB.
                const f32 distance = Gear::length(where - listener_.position);

                return roundAway(
                    distanceCurve->evaluate(std::clamp(distance, distanceCurve->minX, distanceCurve->maxX)) *
                    kMillibelPerDecibel);
            };

            const i64 level = (groupSend.present && (groupSend.flags & kAuxSendOverrides)
                                   ? sendLevel(groupSend)
                                   : i64(sendLevel(setSend)) + (groupSend.present ? groupSend.level : 0)) +
                              sp.userSendMb[slot];

            return mbToLinear(clampMb(level));
        };

        const f32 wetSend = auxSend(kAuxSlotReverb, reverbBus_);
        const f32 echoSend = auxSend(kAuxSlotEcho, echoBus_);

        sp.wetSend = wetSend;
        sp.echoSend = echoSend;

        if (is3d) {
            // 0x5F3830: the per-axis curves of a version-3 insert (resource +0x14..), when its keys name one
            std::array<const LyN::K3D::Curve*, 3> axisCurves{};
            std::array<std::shared_ptr<const LyN::K3D::Curve>, 3> held;

            for (u32 axis = 0; axis < 3; axis++) {
                if (!volume3dInsert->volume3d.curves[axis]) continue;

                held[axis] = curve(volume3dInsert->volume3d.curves[axis]);
                axisCurves[axis] = held[axis].get();
            }

            // 0x5F3DC0: the set's bus's type-2 group insert scales the distances (0x5E0430 finds it)
            Volume3dScale scale;
            bool scaled = false;

            if (sp.set) {
                if (const ActiveGroupInsert* groupInsert =
                        groupInserts_.resolve(kGroupInsertVolume3dScale, sp.set->group, sceneMix_)) {
                    scale = {groupInsert->values[0], groupInsert->values[1], groupInsert->values[2],
                             groupInsert->values[3], groupInsert->weight};
                    scaled = true;
                }
            }

            levelMb += attenuation(volume3dInsert->volume3d, where, inst.params.axes, listener_.position,
                                   config_.rolloff, axisCurves, scaled ? &scale : nullptr);
        }

        const bool matrixPan = panInsert != nullptr;

        // 0x5F26E0: the set's bus's type-0 group insert moves the pan bounds
        PanBoundsOverride panOverride;
        bool panOverridden = false;

        if (matrixPan && sp.set) {
            if (const ActiveGroupInsert* groupInsert =
                    groupInserts_.resolve(kGroupInsertPanBounds, sp.set->group, sceneMix_)) {
                panOverride = {groupInsert->values, groupInsert->weight};
                panOverridden = true;
            }
        }

        const auto positioned =
            matrixPan && inst.params.positioned
                ? positionedPan(panInsert->pan, panInsert->flags, where, listener_.position, listener_.forward,
                                listener_.up, panThresholds_, volume3dInsert ? &volume3dInsert->volume3d : nullptr,
                                inst.params.axes, panOverridden ? &panOverride : nullptr)
                : std::array<PanPair, kPanChannels>{};
        u32 lowpass = kFilterOpenHz;
        u32 highpass = 0;

        if (filter) {
            // 0x5F52A0: the nested filter's mode 0 uses the low cutoff, 1 the high
            // cutoff, 2 both. Curves are evaluated at source-micro distance; with our
            // single listener the executable's weighted mean over micros is that value.
            const u32 mode = filter->version >= kFilterVersionWithMode ? filter->filterFrequencies[0] : 0;

            auto cutoff = [&](u32 base, u32 curveKey) -> u32 {
                if (!curveKey || !inst.params.positioned) return base;

                const auto cutoffCurve = curve(curveKey);
                if (!cutoffCurve) return base;

                const f32 distance = std::max(kFilterMinDistance, Gear::length(where - listener_.position));

                return u32(std::clamp(
                    roundAway(cutoffCurve->evaluate(std::clamp(distance, cutoffCurve->minX, cutoffCurve->maxX))), 0,
                    i32(kFilterOpenHz)));
            };

            if (mode == kFilterModeLowPass || mode == kFilterModeBoth)
                lowpass = cutoff(filter->lowFrequencyCut, filter->curveKey);

            if (mode == kFilterModeHighPass || mode == kFilterModeBoth)
                highpass = cutoff(filter->filterFrequencies[2], filter->highCurveKey);
        }

        if (filter && (filter->insertFlag & kFilterOcclusionFlag) && inst.params.positioned && occlusion_) {
            if (const u32 fieldHz = occlusion_(where)) {
                // 0x5F52A0: the callback's value is clamped to the insert's floor and 20 kHz,
                // then the lowest of it and the set's own low-frequency cut wins.
                // (the clamp bounds are copies: a constant bound by reference compiles to other instructions)
                lowpass = std::min(lowpass, std::clamp(fieldHz, filter->occlusionFrequency, u32(kFilterOpenHz)));
            }
        }

        if (filter && sp.propagationRegistered) {
            // 0x5F5250 opts this set into propagation; 0x5F52A0 -> 0x5CF1F0 reads its probe's +0x1D0,
            // 0 until the probe's first result (no limit then), clamped to the filter insert's floor,
            // then the lesser cutoff wins. The insert instance's +0xC (-10000 at the start, a quarter
            // each update once the cutoff exists, update()) goes into the level register all the while.
            if (sp.propagation.cutoff != 0)
                lowpass = std::min(lowpass,
                                   std::clamp(sp.propagation.cutoff, filter->occlusionFrequency, u32(kFilterOpenHz)));

            levelMb += sp.propagationMb;
        }

        if (sp.set && sp.set->insert(Insert::kMicAngle)) {
            // The micros' angle insert (0x5F6450, its update event): a level on the micro and a cutoff
            Millibel angleLevel = 0;
            u32 angleCutoff = 0;

            if (microAngle(*sp.set, inst.params.positioned ? where : Gear::Vec3{}, angleLevel, angleCutoff)) {
                levelMb += angleLevel;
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

            for (int depth = 0; depth < kBusTreeDepthLimit; depth++) {
                if (const auto lowpassIt = busLowpasses_.find(group); lowpassIt != busLowpasses_.end()) {
                    sp.busInsertHz = lowpassIt->second.frequency;
                    sp.busInsertWeight = lowpassIt->second.weight;
                    lowpass =
                        u32(std::clamp(roundAway(f32(lowpass) + (f32(lowpassIt->second.frequency) - f32(lowpass)) *
                                                                    lowpassIt->second.weight),
                                       0, i32(kFilterOpenHz)));

                    break;
                }

                const SceneMix::Group* parent = sceneMix_.find(group);
                if (!parent || parent->output >= kGroupOutputDevice || parent->output == group) break;

                group = parent->output;
            }
        }

        for (Track& track : sp.tracks) {
            const auto pan = [&]() -> std::array<PanPair, kPanChannels> {
                if (!matrixPan) return {};

                if (inst.params.positioned) return positioned;

                return unpositionedPan(panInsert->pan, panInsert->flags, track.channels, sp.panDraws);
            }();
            const Millibel common = clampMb(levelMb + track.fileVolume);

            track.level = kSilence;

            std::vector<f32> matrix(size_t(track.channels) * 2, 0.0f);

            for (u32 channelIndex = 0; channelIndex < track.channels; channelIndex++) {
                const Millibel channelMb =
                    clampMb(common + (channelIndex < sp.userChannelMb.size() ? sp.userChannelMb[channelIndex] : 0));

                track.level = std::max(track.level, channelMb);

                const f32 gain = sp.emulated ? 0.0f : mbToLinear(channelMb);

                // A user insert's pan coordinate (target 3) on a set with no pan insert: every shipped set that has
                // one is such a set (the pan insert's own values would win over it)
                const std::optional<f32> userPan =
                    channelIndex < sp.userPanChannel.size() && sp.userPanChannel[channelIndex]
                        ? sp.userPanChannel[channelIndex]
                        : sp.userPanAll;

                if (!panInsert && userPan) {
                    const PanPair pair = panFromCoordinate(*userPan);

                    matrix[size_t(channelIndex) * 2] = gain * pair.left;
                    matrix[size_t(channelIndex) * 2 + 1] = gain * pair.right;
                } else if (matrixPan && channelIndex < pan.size()) {
                    matrix[size_t(channelIndex) * 2] = gain * pan[channelIndex].left;
                    matrix[size_t(channelIndex) * 2 + 1] = gain * pan[channelIndex].right;
                } else if (track.channels == 1) {
                    matrix[0] = matrix[1] = gain;
                } else {
                    matrix[size_t(channelIndex) * 2 + (channelIndex & 1)] = gain;
                }
            }

            mixer_.setMatrix(track.voice, matrix);

            track.left = matrix.size() >= 2 ? matrix[0] : 0.0f;
            track.right = matrix.size() >= 2 ? matrix[1] : 0.0f;

            mixer_.setPitch(track.voice, sp.pitch);

            // 0x5D5390 writes the pitched integer frequency to the instance's +0x128,
            // which limitation 3 compares on the next admission (0x5C8F60).
            // (the clamp bounds are copies, as above)
            track.rate = u32(
                roundAway(f32(track.formatRate) * std::clamp(sp.pitch, f32(kPitchFactorMin), f32(kPitchFactorMax))));

            mixer_.setFilter(track.voice, f32(lowpass), f32(highpass), config_.filterResonanceFactor);

            track.lowpass = lowpass;
            track.highpass = highpass;

            mixer_.setReverbSend(track.voice, mbToLinear(track.level) * wetSend);
            mixer_.setEchoSend(track.voice, mbToLinear(track.level) * echoSend);
        }
    }
}

// The frame: SLib's update 0x5C1EC0 and the instances' update 0x5C24E0 in one function, in the exe's order: the
// micro's velocity, the propagation, the deferred starts, the snapshots (so every voice hears the buses they set),
// the buses' effects, then each instance (age, hole, velocities, the stops, each set's feed and play state, the
// multi-player stops, the gains, the commit), the ended sets' signals and probes, the group counts and the pause.
// Long, and kept whole as the one routine.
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
    for (auto& instancePtr : instances_) {
        Instance& inst = *instancePtr;

        if (!inst.pending || inst.ended || inst.stopRequested) continue;  // (a stop request replaced the start's)

        const bool held =
            std::any_of(inst.sets.begin(), inst.sets.end(), [](const SetPlay& sp) { return sp.pauseFlags != 0; }) ||
            std::any_of(inst.snapshots.begin(), inst.snapshots.end(),
                        [](const Snapshot& snapshot) { return snapshot.pauseFlags != 0; });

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

    for (auto& instancePtr : instances_) {
        if (instancePtr->ended || instancePtr->pending) continue;

        for (Snapshot& snapshot : instancePtr->snapshots) {
            if (snapshot.pauseFlags) continue;  // held (0x5C24E0 skips it): no update, no contribution

            updateSnapshot(*instancePtr, snapshot, dt);

            if (!snapshot.mix || snapshot.state == kSnapshotStateEnded || snapshot.weight <= 0) continue;

            reverbBus_.contribute(*snapshot.mix, snapshot.weight);
            echoBus_.contribute(*snapshot.mix, snapshot.weight);
        }
    }

    const auto auxCurve = [this](u32 key) { return key ? curve(key) : nullptr; };

    lastReverb_ = reverbBus_.update(dt, sceneMix_, auxCurve);
    mixer_.setReverb(lastReverb_);
    echoBus_.update(dt, sceneMix_, auxCurve);
    mixer_.setEcho(echoBus_.echo());

    for (auto& instancePtr : instances_) {
        Instance& inst = *instancePtr;

        if (inst.ended) continue;

        if (inst.pending) {  // not started yet (its delay): nothing plays, and its +0x24 isn't kept
            inst.frameVolume = 0;

            // 0x5D5500 at the instance's turn: the stop that replaced its start request
            if (inst.stopRequested) stopInstance(inst);

            continue;
        }

        // 0x5C24E0 updates only the instances without pause flags (+0x18): held, an instance whose
        // live sets and snapshots are all held isn't (one with none left still ends below)
        const bool anyHeld = std::any_of(inst.sets.begin(), inst.sets.end(),
                                         [](const SetPlay& sp) { return sp.pauseFlags != 0 && !sp.finished; }) ||
                             std::any_of(inst.snapshots.begin(), inst.snapshots.end(), [](const Snapshot& snapshot) {
                                 return snapshot.pauseFlags != 0 && snapshot.state != kSnapshotStateEnded;
                             });
        const bool held = anyHeld &&
                          std::all_of(inst.sets.begin(), inst.sets.end(),
                                      [](const SetPlay& sp) { return sp.pauseFlags != 0 || sp.finished; }) &&
                          std::all_of(inst.snapshots.begin(), inst.snapshots.end(), [](const Snapshot& snapshot) {
                              return snapshot.pauseFlags != 0 || snapshot.state == kSnapshotStateEnded;
                          });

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

        if (inst.params.positioned) {
            for (SetPlay& sp : inst.sets) {
                if (sp.finished || !sp.propagationRegistered) continue;

                // 0x5F52A0, once the probe has a cutoff (its step is above, 0x5CD310 runs first): the
                // insert instance's +0xC >>= 2 (an arithmetic shift: -10000, -2500, -625, -157, -40,
                // -10, -3, then -1 for good), then the level register adds it
                if (sp.propagation.cutoff != 0 && sp.propagationMb != 0) sp.propagationMb >>= 2;
            }
        }

        if (inst.stopping && !inst.sets.empty()) {
            inst.stopAge += dt;

            if (inst.stopAge >= inst.stopDuration) {
                for (SetPlay& sp : inst.sets) {
                    // A sorted sequence's outro plays to its end without a fade-out; with one it ends
                    // with the fade (the insert's end, 0x5F4D00 -> 0x5C7900)
                    if (sp.seqStopping && inst.stopDuration <= 0) continue;

                    for (Track& track : sp.tracks) mixer_.stop(track.voice);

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
                    for (const Track& track : sp.tracks) mixer_.stop(track.voice);

                    sp.finished = true;
                    continue;
                }
            }

            chainFeed(sp);  // a chain's queue, a few files ahead (0x5E2A90, 0x5E39B0)
            virtualise(sp);  // 0x5C8CC0, from the levels of the last update
            urgentUpdate(sp);  // 0x5C8A20's end

            if (sp.finished) continue;

            bool playing = false;

            for (const Track& track : sp.tracks) playing |= mixer_.playing(track.voice);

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

        for (Instance::MultiGroup& multiGroup : inst.multiGroups) {
            if (multiGroup.stopSent) continue;

            bool firstAlive = false;

            for (size_t i = multiGroup.setBegin; i < multiGroup.firstSetEnd; ++i) firstAlive |= !inst.sets[i].finished;

            for (size_t i = multiGroup.snapshotBegin; i < multiGroup.firstSnapshotEnd; ++i)
                firstAlive |= inst.snapshots[i].state != kSnapshotStateEnded;

            if (firstAlive) continue;

            multiGroup.stopSent = true;

            // 0x5DB2F0 calls 0x5D5560(2) on each child.  Sets receive
            // their stop inserts, while snapshots take 0x5DBED0's fade-out.
            for (size_t i = multiGroup.setBegin; i < multiGroup.setEnd; ++i) {
                SetPlay& sp = inst.sets[i];

                if (sp.finished || sp.groupStopping) continue;

                updateUsers(inst, sp, 2);

                const bool played = modeStop(sp);  // a sequence or a chain goes on by its stop (0x5C85F0)

                sp.groupStopping = true;

                if (sp.set) {
                    if (const Insert* fadeOut = sp.set->insert(Insert::kFadeOut))
                        sp.groupStopDuration = fadeOut->duration;
                }

                if (played && sp.groupStopDuration <= 0) {
                    sp.groupStopping = false;
                } else if (sp.groupStopDuration <= 0) {
                    for (const Track& track : sp.tracks) mixer_.stop(track.voice);

                    sp.finished = true;
                }
            }

            for (size_t i = multiGroup.snapshotBegin; i < multiGroup.snapshotEnd; ++i) stopSnapshot(inst.snapshots[i]);
        }

        // 0x5C24E0: the request (0x5D5500) runs after the instance's own step (vt+0x34): a stop asked since the last
        // update starts here, so a fade-out counts from the next update (0x5D5560(2), System::stop)
        if (inst.stopRequested) stopInstance(inst);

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

    for (auto& inst : instances_) {
        for (SetPlay& sp : inst->sets) {
            if (sp.finished || inst->ended) {
                signalsEnd(sp);

                // 0x5C72C9 / 0x5C74E8 -> 0x5D0630: the instance's probe goes, a keyed one is let go of
                probeRelease(sp);
            }
        }
    }

    instances_.erase(std::remove_if(instances_.begin(), instances_.end(),
                                    [](const auto& instancePtr) { return instancePtr->ended; }),
                     instances_.end());

    commitGroupStates();
    pauseStep(dt);  // 0x5C1EC0's 0x5C4440, after the lists' updates
}

// 0x5DF210's tail: each group's count is added to every group above it (the groups in the scene mix's order, so
// a parent listed after its child counts the child twice: only zero or not is read), then this update's counts
// become the committed ones the sound kits read and the next update's start from zero
void System::commitGroupStates() {
    for (const SceneMix::Group& group : sceneMix_.groups) {
        if (!group.defined || group.id >= kGroupStates || groupCounts_[group.id] == 0) continue;

        u32 parent = group.output;

        for (int depth = 0; parent < kGroupStates && depth < int(kGroupStates); depth++) {
            groupCounts_[parent] = u16(groupCounts_[parent] + groupCounts_[group.id]);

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

    if (const auto limitIt = customLimits_.find(kitKey); limitIt != customLimits_.end())
        total += limitIt->second;  // 0x00B7E870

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

    std::string description;

    for (const SetPlay& sp : inst->sets) {
        if (!sp.admitted && !inst->pending) continue;  // (a deferred play names its sets before its start admits them)

        if (!description.empty()) description += ", ";

        description += lib_.nameOf(sp.key);

        if (sp.set) description += Gear::format(" (%d mB, bus %u)", sp.volume, sp.set->group);
    }

    for (const Snapshot& snapshot : inst->snapshots) {
        if (!description.empty()) description += ", ";

        description += "snapshot " + lib_.nameOf(snapshot.key);
    }

    return description;
}

std::vector<System::InstanceId> System::liveInstances() const {
    std::vector<InstanceId> out;

    for (const auto& instancePtr : instances_) {
        if (!instancePtr->ended) out.push_back(instancePtr->id);
    }

    return out;
}

std::vector<System::VoiceInfo> System::voices(InstanceId id) const {
    std::vector<VoiceInfo> out;
    const Instance* inst = find(id);

    if (!inst) return out;

    for (const SetPlay& sp : inst->sets) {
        if (!sp.admitted) continue;

        for (const Track& track : sp.tracks) {
            VoiceInfo info;

            info.setKey = sp.key;
            info.waveKey = track.waveKey;
            info.bus = sp.set ? sp.set->group : 0;
            info.level = track.level;
            info.userVolume = clampMb(sp.userMb);
            info.pitch = sp.pitch;
            info.lowpass = track.lowpass;
            info.highpass = track.highpass;
            info.userLowCut = sp.userLowCut;
            info.left = track.left;
            info.right = track.right;
            info.wetSend = sp.wetSend;
            info.echoSend = sp.echoSend;

            if (sp.propagationRegistered) {
                info.probed = true;
                info.keyed = sp.propagation.keyObject != nullptr;
                info.blocked = sp.propagation.blocked;
                info.probeCutoff = sp.propagation.cutoff;
                info.probeState = sp.propagation.state;
                info.probeMute = sp.propagationMb;
                info.probeListener = sp.propagation.listener;
                info.probeSource = sp.propagation.source;
            }

            info.preBusLowpass = sp.preBusLowpass;
            info.busInsertHz = sp.busInsertHz;
            info.busInsertWeight = sp.busInsertWeight;

            out.push_back(info);
        }
    }

    for (const Snapshot& snapshot : inst->snapshots) {
        if (snapshot.state == kSnapshotStateEnded) continue;

        VoiceInfo info;

        info.setKey = snapshot.key;
        info.snapshot = true;
        info.weight = snapshot.weight;
        info.level = snapshot.fade;

        out.push_back(info);
    }

    return out;
}

}  // namespace LyN::Sound
