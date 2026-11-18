#include "Tools/Sound/SoundMixerChecks.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "Sound/SLib/Mixer/Positioning.h"
#include "Sound/SLib/Mixer/Volume.h"

// SoundMixerChecks (source): two zd_sound commands that look at the scene-mix snapshots (.smx files, the mixer's
// "snapshots" of bus levels, effects and per-file levels):
//   --scan-mix-tags (scanMixTags)   one line per shipped scene mix with what the engine's parser holds of it
//                                   (tools/check_scene_mix_tags.py compares it with tools/sound_smx_tags.py's walk)
//   --selftest-mixer (selfTestMixer) the mixer's pieces played through the sound system with the shipped data
// Specified by docs/sound_audit/gaps.md (area A); the numbers come from the exe's own arithmetic (the address in
// the line of each scenario).
// Was: sound_mixer_check.h / sound_mixer_check.cpp (no class of its own; global-namespace functions, as before).

// Every scenario plays real snapshots and sets through snd::System, one update at a time, and compares what the mixer
// holds with the number the exe's code gives (the address in the line). Each scenario names the gap it closes
// (docs/sound_audit/gaps.md); without the change its line fails.
namespace {

// One update step of the sound system: 1/60 s
constexpr float kFrame = 1.0f / 60.0f;

// Frames the scenarios let the system run after a play, a stop or a destroy, so that the mixer has applied it
constexpr int kSettleFrames = 3;

// The shorter wait after a probe voice is destroyed
constexpr int kProbeSettleFrames = 2;

// The frames of the longer waits (a fade, a tail, a snapshot's life)
constexpr int kFadeWaitFrames = 300;
constexpr int kLongWaitFrames = 600;
constexpr int kTailWaitFrames = 3000;
constexpr int kReverbArrivalLimitFrames = 1200;

// The aux slot effect classes the SA-005 scenario expects (the project mix: 0x5F7840)
constexpr u32 kEffectClassNone = 3;     // the project mix gives every slot class 3, no effect
constexpr u32 kEffectClassRoom = 1;     // the room's reverb [I: the test's own expectation, not traced further]
constexpr u32 kEffectClassOutdoor = 0;  // the outdoor mix's echo on slot 1 [I: the test's own expectation]

// Millibel levels of the shipped data the scenarios read back
constexpr LyN::Sound::Millibel kGunBusLevel = -400;        // SMX_Gun_Automatic's bus level (SA-002)
constexpr LyN::Sound::Millibel kSilentFileLevel = -10000;  // the level a snapshot's per-file list gives a set (SA-004)
constexpr LyN::Sound::Millibel kFocusBusDuck = 1208;  // Focus_Chill's duck of its bus (SA-004), read as -1208 mB
constexpr LyN::Sound::Millibel kRainBusLevel = 417;  // the heavy rain mix's bus level (SA-003)
constexpr LyN::Sound::Millibel kAudibleLevel = -4000;  // loud enough to see a change (SA-006)
constexpr LyN::Sound::Millibel kConeBehindLevel = -10000;  // the cone's level behind its axis without a curve (SA-009)

// A curve's value is in decibels; the mixer holds millibels
constexpr f32 kMillibelsPerDecibel = 100.0f;

// The ids of the mixer's buses the scenarios name
constexpr u32 kMusicBus = 12;  // the bus the heartbeat mix ducks (SA-002)
constexpr u32 kWaterLabyrinthBus = 15;  // the bus of Tower_WaterLabyrinth's type-2 group insert (SA-006)
constexpr u32 kBelowLabyrinthBusFirst = 16;  // [I] the two buses below it the scenario also accepts (SA-006)
constexpr u32 kBelowLabyrinthBusSecond = 17;

// SA-003: the heavy rain mix reads global parameter 5 through tag 19; its source id and the game value
constexpr u32 kGlobalParameterSource = 0x16;  // paramVolume.source of global parameter 5
constexpr u32 kRainGameParameter = 5;

// SA-005: the room mix's wait for the fade out and the swap before the new class arrives
constexpr int kArrivalAfterFrames = 3;

// SA-007: the distances the body-fall set is measured at, in metres (the axis curve is read at the same three)
constexpr f32 kNearDistance = 2.0f;
constexpr f32 kMidDistance = 9.0f;
constexpr f32 kFarDistance = 26.0f;

// SA-006: the pan insert's channel flag of the scenario (the first channel)
constexpr u32 kPanChannelFlag = 0x10000u;

// SA-006: the group insert type that stretches a 3D volume insert's distances, and its payload in words
constexpr u32 kVolume3dGroupInsertType = 2;
constexpr size_t kVolume3dGroupInsertWords = 4;

// SA-006: a set's 3D volume insert flag bit the scenario needs, the fraction of the mid-to-far span where the source
// is placed, and the span the far distance must exceed the mid one by
constexpr u32 kVolume3dCurveFlagBit = 1;
constexpr f32 kBetweenMidAndFar = 0.1f;
constexpr f32 kMinimumSpan = 5.0f;
constexpr float kCentredDifferenceLimit = 1e-6f;

// SA-009: the Doppler scenario (0x5F44E0)
constexpr f32 kDopplerStartX = 100.0f;  // where the helicopter starts, metres from the listener
constexpr f32 kDopplerStepPerFrame = 2.0f;  // 2 m a frame toward the listener: 120 m/s
constexpr int kDopplerSteps = 5;
constexpr f32 kDopplerClosingSpeed = 120.0f;  // the speed the steps make, metres a second
constexpr f32 kDopplerSpeedDivisor = 300.0f;  // [I] the insert's divisor in the factor's formula (0x5F44E0)
constexpr f32 kDopplerTolerance = 2e-3f;
constexpr int kDopplerRestFrames = 4;

// SA-009: the cone scenario places the listener this far ahead of and behind the cone's axis, in metres
constexpr f32 kConeListenerDistance = 1.5f;

// SA-008: the insert's clock runs 5 s (the frames of the check), and the relative tolerance of the send
constexpr int kSendFrames = 300;
constexpr f32 kSendRelativeTolerance = 0.02f;
constexpr f32 kSendEpsilon = 1e-6f;
constexpr f32 kSendAbsoluteTolerance = 1e-4f;
constexpr u32 kUserTargetAuxSend0 = 5;  // user-insert target 5: the aux send 0 (0x5CB710)
constexpr int kWhisperFrames = 600;  // its first file starts after a delay of 3 s
constexpr f32 kPanSideLimit = 1e-3f;

// SA-022: the cap of the search for the snapshot's stop timer, in frames
constexpr int kTimerSearchLimit = 200;

// the extension's length: ".set" and ".smx" are both 4 characters
constexpr size_t kExtensionLength = 4;

struct Check {
    int failures = 0;

    void expect(bool ok, const std::string& what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
        if (!ok) failures++;
    }
};

u32 keyOf(const LyN::BigFile::Library& library, const std::string& name) {
    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name == name) return entry.key;
        }
    }

    return 0;
}

void frames(LyN::Sound::System& system, int count) {
    for (int i = 0; i < count; i++) system.update(kFrame);
}

LyN::Sound::Millibel levelOf(const LyN::Sound::System& system, LyN::Sound::System::InstanceId id) {
    for (const auto& voice : system.voices(id)) {
        if (!voice.snapshot) return voice.level;
    }

    return LyN::Sound::kSilence - 1;  // no voice
}

LyN::Sound::Millibel groupLevel(const LyN::Sound::SceneMix& mix, u32 group) {
    const LyN::Sound::SceneMix::Group* found = mix.find(group);

    return found ? found->level : 0;
}

}  // namespace

int scanMixTags(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    std::vector<std::pair<std::string, u32>> mixes;
    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() > kExtensionLength &&
                entry.name.substr(entry.name.size() - kExtensionLength) == ".smx")
                mixes.push_back({entry.name, entry.key});
        }
    }

    std::sort(mixes.begin(), mixes.end());
    mixes.erase(std::unique(mixes.begin(), mixes.end()), mixes.end());

    for (const auto& [name, key] : mixes) {
        const auto mix = system.sceneMixResource(key);
        if (!mix) {
            std::printf("%s unreadable\n", name.c_str());
            continue;
        }

        std::printf("%s complete=%d version=%#x priority=%u time=%.6g", name.c_str(), mix->complete ? 1 : 0,
                    mix->version, mix->priority, mix->time);

        std::printf(" excluded=[");
        for (size_t i = 0; i < mix->excludedKeys.size(); i++) {
            std::printf("%s%08X", i ? "," : "", mix->excludedKeys[i]);
        }

        std::printf("] files=[");
        for (size_t i = 0; i < mix->mixFileLevels.size(); i++) {
            std::printf("%s%08X:%d", i ? "," : "", mix->mixFileLevels[i].key, mix->mixFileLevels[i].level);
        }

        std::printf("] overriding=%u ducking=%u", mix->overriding, mix->autoDucking);

        const auto& paramVolume = mix->paramVolume;
        if (paramVolume.present) {
            std::printf(" paramVolume=%u,%u,%u,%.6g,%.6g,%.6g,%08X", paramVolume.mode, paramVolume.mute,
                        paramVolume.source, paramVolume.smooth, paramVolume.target, paramVolume.rate,
                        paramVolume.curveKey);
        }

        std::printf(" groups=%zu\n", std::count_if(mix->groups.begin(), mix->groups.end(),
                                                   [](const auto& group) { return group.defined; }));
    }

    return 0;
}

// The eleven scenarios, one block each, in the order of the original (each block starts with its gap's name and the
// addresses it checks). Kept as one function: cutting each block into a function of its own was tried in wave 6b, and
// it changed the stack frame and the whole instruction stream of the function (cleanup_asm_compare.py counted 24296
// differing lines and the string-throw helpers came and went), which no step-by-step judge can call harmless.
int selfTestMixer(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    Check check;
    const u32 setType = u32(LyN::Sound::SlibType::Set);
    const u32 mixType = u32(LyN::Sound::SlibType::SceneMix);

    // ---- SA-005: the aux slot's effect class (0x5DDF90, 0x5DE620, 0x5DE520, 0x5DE5A0) ----
    // The project mix gives every slot class 3, no effect (0x5F7840; its aux voice has no platform effect, 0x5D8E70,
    // and is muted, 0x5D86A0). A room's reverb replaces it by a fade out, a swap and a fade in, and the reverb is
    // replaced by it again when no snapshot offers one: the tail does not stay for ever.
    {
        const auto& project = system.sceneMix();
        check.expect(project.complete && project.reverb[0].defined && project.reverb[0].type == kEffectClassNone &&
                         project.reverb[1].defined && project.reverb[1].type == kEffectClassNone,
                     "SA-005 the project mix parses to its end and gives slots 0 and 1 the no-effect class 3");

        frames(system, kSettleFrames);
        check.expect(system.reverbPreset().type == kEffectClassNone && system.echoPreset().type == kEffectClassNone,
                     "SA-005 before any snapshot both slots hold the no-effect class");

        const u32 room = keyOf(library, "SafeHouse_Room_Living.smx");
        const auto roomId = system.play(room, mixType);
        int arrival = -1;

        for (int i = 1; i <= kReverbArrivalLimitFrames && arrival < 0; i++) {
            system.update(kFrame);
            if (system.reverbPreset().type == kEffectClassRoom) arrival = i;
        }

        check.expect(
            arrival > kArrivalAfterFrames,
            "SA-005 the room reverb replaces the no-effect class only after its fade out and the swap (frame " +
                std::to_string(arrival) + ")");

        frames(system, kFadeWaitFrames);
        check.expect(system.reverbPreset().type == kEffectClassRoom,
                     "SA-005 while the room's snapshot lives its reverb is the slot's effect");

        system.stop(roomId);
        int departure = -1;
        for (int i = 1; i <= kTailWaitFrames && departure < 0; i++) {
            system.update(kFrame);
            if (system.reverbPreset().type == kEffectClassNone) departure = i;
        }

        check.expect(departure > 0,
                     "SA-005 the reverb goes when the room's snapshot ends: back to the no-effect class (frame " +
                         std::to_string(departure) + ")");

        const u32 street = keyOf(library, "Ext_Street_Large_REV_ECH.smx");
        const auto outdoorId = system.play(street, mixType);
        frames(system, kLongWaitFrames);
        check.expect(system.echoPreset().type == kEffectClassOutdoor,
                     "SA-005 an outdoor mix brings its echo on slot 1");

        system.stop(outdoorId);
        frames(system, kTailWaitFrames);
        check.expect(system.echoPreset().type == kEffectClassNone, "SA-005 and the echo goes with it");
    }

    // ---- SA-002: the exclusive-ducking cap (0x5D68F0) ----
    {
        const u32 gun = keyOf(library, "SMX_Gun_Automatic.smx");
        const auto gunMix = system.sceneMixResource(gun);
        u32 bus = 0;

        if (gunMix) {
            for (const auto& group : gunMix->groups) {
                if (group.defined && group.level == kGunBusLevel) bus = group.id;
            }
        }

        check.expect(gunMix && gunMix->autoDucking && gunMix->complete && bus,
                     "SA-002 SMX_Gun_Automatic parses with the flag and its -400 mB bus");

        LyN::Sound::PlayParams halfWeight;
        halfWeight.volume = LyN::Sound::linearToMb(0.6f);

        const auto firstGun = system.play(gun, mixType, halfWeight);
        frames(system, kSettleFrames);
        const LyN::Sound::Millibel busAfterOne = system.busOffset(bus);

        const auto secondGun = system.play(gun, mixType, halfWeight);
        frames(system, kSettleFrames);
        const LyN::Sound::Millibel busAfterTwo = system.busOffset(bus);

        const LyN::Sound::Millibel expectedAfterOne = LyN::Sound::clampMb(
            LyN::Sound::roundAway(f32(kGunBusLevel) * LyN::Sound::mbToLinear(LyN::Sound::linearToMb(0.6f))));

        check.expect(busAfterOne == expectedAfterOne, "SA-002 one instance at weight 0.6 ducks the bus by " +
                                                          std::to_string(expectedAfterOne) + " mB (" +
                                                          std::to_string(busAfterOne) + ")");
        check.expect(
            busAfterTwo == kGunBusLevel,
            "SA-002 a second at 0.6 adds only what is left of 1: the bus holds -400 mB, not the stacked sum (" +
                std::to_string(busAfterTwo) + ")");

        system.destroy(firstGun);
        system.destroy(secondGun);
        frames(system, kSettleFrames);

        // A mix without the flag stacks (the control)
        const u32 heartbeat = keyOf(library, "Smx_NoMoreLife_HeartBeat.smx");
        const auto heartbeatMix = system.sceneMixResource(heartbeat);
        const auto firstBeat = system.play(heartbeat, mixType);

        frames(system, kSettleFrames);
        const auto secondBeat = system.play(heartbeat, mixType);
        frames(system, kSettleFrames);

        check.expect(heartbeatMix && !heartbeatMix->autoDucking &&
                         system.busOffset(kMusicBus) == 2 * groupLevel(*heartbeatMix, kMusicBus),
                     "SA-002 a mix without the flag still stacks: two heartbeats duck the music bus by twice its "
                     "level (" +
                         std::to_string(system.busOffset(kMusicBus)) + ")");

        system.destroy(firstBeat);
        system.destroy(secondBeat);
        frames(system, kSettleFrames);
    }

    // ---- SA-004: per-file levels (0x5E04B0, 0x5E0190) ----
    {
        const u32 mixKey = keyOf(library, "Animals_ShutUp_6s.smx");
        const auto listMix = system.sceneMixResource(mixKey);

        // the first of the snapshot's files that sounds at once (some start after a delay)
        u32 listed = 0;
        if (listMix) {
            for (const auto& file : listMix->mixFileLevels) {
                if (listed) break;

                const auto probe = system.play(file.key, setType);
                frames(system, kSettleFrames);

                if (probe && levelOf(system, probe) > LyN::Sound::kSilence) listed = file.key;
                if (probe) system.destroy(probe);

                frames(system, kProbeSettleFrames);
            }
        }

        const u32 other = keyOf(library, "Amb_SafeHouse_Room_Hall.set");
        const auto listedId = system.play(listed, setType);
        const auto otherId = system.play(other, setType);

        frames(system, kSettleFrames);
        const LyN::Sound::Millibel listedBefore = levelOf(system, listedId);
        const LyN::Sound::Millibel otherBefore = levelOf(system, otherId);

        const auto mixId = system.play(mixKey, mixType);
        frames(system, kSettleFrames);

        check.expect(listedBefore > LyN::Sound::kSilence && levelOf(system, listedId) == LyN::Sound::kSilence,
                     "SA-004 a set in a snapshot's per-file list takes its -10000 mB (" + std::to_string(listedBefore) +
                         " -> " + std::to_string(levelOf(system, listedId)) + ")");
        check.expect(levelOf(system, otherId) == otherBefore, "SA-004 a set not in the list is left alone");

        system.destroy(mixId);
        frames(system, kSettleFrames);

        check.expect(levelOf(system, listedId) == listedBefore,
                     "SA-004 and gets its level back when the snapshot is gone");

        system.destroy(listedId);
        system.destroy(otherId);
        frames(system, kSettleFrames);

        // overriding (tag 18): the level moves toward the file's by the weight
        const u32 needle = keyOf(library, "CINE_08_Doc_Needle_VI_01.smx");
        const u32 speaker = keyOf(library, "Sfx_Speaker_Doc_Bunker_On.set");
        const auto speakerId = system.play(speaker, setType);

        frames(system, kSettleFrames);
        const LyN::Sound::Millibel speakerLevel = levelOf(system, speakerId);

        LyN::Sound::PlayParams halfWeight;
        halfWeight.volume = LyN::Sound::linearToMb(0.5f);

        const auto needleId = system.play(needle, mixType, halfWeight);
        frames(system, 24);  // into its 0.5 s fade in; the weight is read below
        const f32 weight = system.voices(needleId).empty() ? 0.0f : system.voices(needleId).front().weight;

        // the snapshot also ducks buses (15, 29, 33) by its weight: the set's bus level is what the record moves
        const u32 speakerBus = system.set(speaker)->group;
        const LyN::Sound::Millibel busNow = system.busLevel(speakerBus);
        const LyN::Sound::Millibel expected =
            LyN::Sound::clampMb(LyN::Sound::roundAway((f32(kSilentFileLevel) - f32(busNow)) * weight + f32(busNow)));

        check.expect(speakerLevel > LyN::Sound::kSilence && weight > 0 &&
                         system.setBusLevel(speakerBus, speaker) == expected,
                     "SA-004 an overriding snapshot moves the set's bus level toward its file's by the weight: bus " +
                         std::to_string(busNow) + " -> " + std::to_string(system.setBusLevel(speakerBus, speaker)) +
                         " at weight " + std::to_string(weight) + " (" + std::to_string(expected) + ")");

        system.destroy(needleId);
        system.destroy(speakerId);
        frames(system, kSettleFrames);
    }

    // ---- SA-004: excluded files (0x5E0130, 0x5DF210): the registered snapshot's bus levels skip the sets it names ----
    {
        const u32 focus = keyOf(library, "Focus_Chill.smx");
        const u32 gate = keyOf(library, "GPE_Doors_WallGate_Open.set");
        const auto gateSet = system.set(gate);

        // a set on the same bus that the list does not name
        u32 control = 0;
        for (const auto& archive : library.archives()) {
            for (const LyN::BigFile::Entry& entry : archive->entries()) {
                if (control || entry.name.size() < kExtensionLength ||
                    entry.name.substr(entry.name.size() - kExtensionLength) != ".set")
                    continue;

                const auto candidate = system.set(entry.key);
                bool timed = false;
                if (candidate) {
                    for (const LyN::Sound::Insert& insert : candidate->inserts) {
                        timed |= insert.isUser() || insert.type == LyN::Sound::Insert::kFadeIn ||
                                 insert.type == LyN::Sound::Insert::kFadeOut;
                    }
                }

                if (candidate && gateSet && candidate->group == gateSet->group && entry.key != gate &&
                    candidate->playMode == 0 && !candidate->files.empty() &&
                    candidate->fileTypes[0] == u32(LyN::Sound::SlibType::Wave) &&
                    !candidate->insert(LyN::Sound::Insert::kVolume3d) && !timed && candidate->fileDescs[0].delay == 0)
                    control = entry.key;
            }
        }

        const auto gateId = system.play(gate, setType);
        const auto controlId = control ? system.play(control, setType) : 0;
        frames(system, kSettleFrames);
        const LyN::Sound::Millibel gateBefore = levelOf(system, gateId);
        const LyN::Sound::Millibel controlBefore = levelOf(system, controlId);

        const auto focusId = system.play(focus, mixType);
        frames(system, kSettleFrames);

        check.expect(control && gateBefore > LyN::Sound::kSilence && controlBefore > LyN::Sound::kSilence,
                     "SA-004 a set with no inserts shares the excluded set's bus");
        check.expect(levelOf(system, gateId) == gateBefore,
                     "SA-004 the excluded set does not hear the snapshot's -1208 mB on its bus (" +
                         std::to_string(gateBefore) + " -> " + std::to_string(levelOf(system, gateId)) + ")");
        check.expect(levelOf(system, controlId) == controlBefore - kFocusBusDuck,
                     "SA-004 another set on that bus does (" + std::to_string(controlBefore) + " -> " +
                         std::to_string(levelOf(system, controlId)) + ")");

        system.destroy(focusId);
        system.destroy(gateId);
        if (controlId) system.destroy(controlId);
        frames(system, kSettleFrames);
    }

    // ---- SA-003: tag 19, the volume from a curve of a game value (0x5EF6D0) ----
    {
        const u32 rain = keyOf(library, "SMX_HeavyRain_No3DVol.smx");
        const auto rainMix = system.sceneMixResource(rain);
        const bool parsed = rainMix && rainMix->complete && rainMix->paramVolume.present &&
                            rainMix->paramVolume.source == kGlobalParameterSource;

        check.expect(parsed,
                     "SA-003 the heavy rain's mix parses through tag 19 to its end, reading global parameter 5");
        if (parsed) {
            const auto curve = system.curve(rainMix->paramVolume.curveKey);
            u32 bus = 0;
            for (const auto& group : rainMix->groups) {
                if (group.defined && group.level == kRainBusLevel) bus = group.id;
            }

            const f32 curveX[2] = {curve->minX, curve->maxX};
            LyN::Sound::Millibel offsets[2] = {};
            LyN::Sound::Millibel expected[2] = {};

            for (int i = 0; i < 2; i++) {
                system.setGameParam(kRainGameParameter, curveX[i]);
                const auto rainId = system.play(rain, mixType);
                frames(system, kSettleFrames);

                offsets[i] = system.busOffset(bus);
                const LyN::Sound::Millibel curveLevel =
                    LyN::Sound::roundAway(curve->evaluate(curveX[i]) * kMillibelsPerDecibel);
                expected[i] = LyN::Sound::clampMb(LyN::Sound::roundAway(
                    f32(kRainBusLevel) * LyN::Sound::mbToLinear(LyN::Sound::clampMb(curveLevel))));

                system.destroy(rainId);
                frames(system, kSettleFrames);
            }

            check.expect(bus && offsets[0] == expected[0] && offsets[1] == expected[1] && offsets[0] != offsets[1],
                         "SA-003 the snapshot's bus follows the curve of global 5: " + std::to_string(offsets[0]) +
                             " mB at x " + std::to_string(curveX[0]) + ", " + std::to_string(offsets[1]) + " mB at x " +
                             std::to_string(curveX[1]));

            system.setGameParam(kRainGameParameter, 0.0f);
        }

        // (the array keeps its old name `lost`: a local constant's symbol carries it, and the object stays equal)
        const char* lost[] = {"Amb_Sfx_RainObject_Smx.smx", "Music_MusicOff_MusicRadioVolumeDrecrease.smx"};
        for (const char* name : lost) {
            const auto lostMix = system.sceneMixResource(keyOf(library, name));
            check.expect(lostMix && lostMix->complete && lostMix->autoDucking,
                         std::string("SA-003 ") + name + " reaches its exclusive-ducking tag");
        }
    }

    // ---- SA-007: the 3D volume insert's per-axis curves (0x5F3830) ----
    {
        std::string found;
        u32 setKey = 0;
        for (const auto& archive : library.archives()) {
            for (const LyN::BigFile::Entry& entry : archive->entries()) {
                if (setKey || entry.name.rfind("Zmb_Gen_Sfx_BodyFall_", 0) != 0 ||
                    entry.name.size() < kExtensionLength ||
                    entry.name.substr(entry.name.size() - kExtensionLength) != ".set")
                    continue;

                const auto candidate = system.set(entry.key);
                const LyN::Sound::Insert* volume3dInsert =
                    candidate ? candidate->insert(LyN::Sound::Insert::kVolume3d) : nullptr;

                if (volume3dInsert && volume3dInsert->volume3d.curves[0]) {
                    setKey = entry.key;
                    found = entry.name;
                }
            }
        }

        check.expect(setKey != 0, "SA-007 a zombie body-fall set names a curve for its 3D volume (" + found + ")");
        if (setKey) {
            const auto set = system.set(setKey);
            const LyN::Sound::Volume3d& volume3d = set->insert(LyN::Sound::Insert::kVolume3d)->volume3d;
            const auto curve = system.curve(volume3d.curves[0]);
            LyN::Sound::Millibel measured[3] = {};
            const f32 distances[3] = {kNearDistance, kMidDistance, kFarDistance};

            // one instance moved along the x axis: its random volume stays, and so do all but the distance's terms
            LyN::Sound::PlayParams params;
            params.positioned = true;
            params.position = {distances[0], 0, 0};
            const auto bodyFallId = system.play(setKey, setType, params);
            for (int i = 0; i < 3; i++) {
                system.setPosition(bodyFallId, {distances[i], 0, 0});
                frames(system, kSettleFrames);

                // the level without the user inserts' (some of these sets also read the distance, source 0x33)
                const auto voices = system.voices(bodyFallId);
                measured[i] = voices.empty() ? 0 : voices.front().level - voices.front().userVolume;
            }

            system.destroy(bodyFallId);
            frames(system, kProbeSettleFrames);

            auto atDistance = [&](f32 distance) {
                return LyN::Sound::roundAway(curve->evaluate(std::min(std::max(distance, curve->minX), curve->maxX)) *
                                             kMillibelsPerDecibel);
            };

            const bool shape = measured[0] - measured[1] == atDistance(kNearDistance) - atDistance(kMidDistance) &&
                               measured[1] - measured[2] == atDistance(kMidDistance) - atDistance(kFarDistance);
            const bool differs = atDistance(kNearDistance) - atDistance(kFarDistance) !=
                                 LyN::Sound::attenuationAxis(volume3d, 0, kNearDistance) -
                                     LyN::Sound::attenuationAxis(volume3d, 0, kFarDistance);

            check.expect(shape && differs,
                         "SA-007 the level follows the authored curve with distance, not the near/mid/far law: " +
                             std::to_string(measured[0]) + " / " + std::to_string(measured[1]) + " / " +
                             std::to_string(measured[2]) + " mB at 2 / 9 / 26 m; the curve " +
                             std::to_string(atDistance(kNearDistance)) + " / " +
                             std::to_string(atDistance(kMidDistance)) + " / " +
                             std::to_string(atDistance(kFarDistance)));
        }
    }

    // ---- SA-022: the snapshot's stop timer only asks (0x5D5560), SLib runs the stop at the next update (0x5D5500) ----
    {
        const u32 shot = keyOf(library, "SMX_Gun_Shoot.smx");
        const auto shotMix = system.sceneMixResource(shot);
        const auto shotId = system.play(shot, mixType);
        f32 timer = shotMix ? shotMix->time : 0.0f;
        int expiry = 0;

        for (int i = 1; i <= kTimerSearchLimit && !expiry; i++) {
            timer -= kFrame;
            if (timer <= 0) expiry = i;
        }

        std::vector<f32> weights;
        for (int i = 1; i <= expiry + 3; i++) {
            system.update(kFrame);
            const auto voices = system.voices(shotId);
            weights.push_back(voices.empty() ? 0.0f : voices.front().weight);
        }

        // the timer runs out on update `expiry`; the stop (the fade out's first step) is the next update's
        check.expect(expiry > 0 && weights[expiry - 1] == 1.0f && weights[expiry] == 1.0f && weights[expiry + 1] < 1.0f,
                     "SA-022 the timer that runs out on update " + std::to_string(expiry) +
                         " starts the fade out on the next: weights " + std::to_string(weights[expiry - 1]) + " " +
                         std::to_string(weights[expiry]) + " " + std::to_string(weights[expiry + 1]));

        system.destroy(shotId);
        frames(system, kSettleFrames);
    }

    // ---- SA-006: group inserts 0 (the pan insert's bounds) and 2 (the 3D volume insert's distances), 0x5E0430 ----
    {
        // type 0 at the function the engine calls (0x5F26E0): a scale of 0 centres a source off to the side
        LyN::Sound::Insert::Pan pan;
        pan.bounds[0] = {2.0f, -1.0f, 1.0f, 0.0f};
        pan.bounds[1] = {2.0f, -1.0f, 1.0f, 0.0f};
        pan.channelFlags[0] = kPanChannelFlag;

        const LyN::Sound::PanThresholds thresholds;
        const Gear::Vec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        const auto plain = LyN::Sound::positionedPan(pan, kPanChannelFlag, {1, -5, 0}, {0, 0, 0}, {0, 1, 0}, {0, 0, 1},
                                                     thresholds, nullptr, axes);
        LyN::Sound::PanBoundsOverride centre;

        centre.values = {0, 0, -1, -1, 1, 1};
        centre.weight = 1.0f;
        const auto centred = LyN::Sound::positionedPan(pan, kPanChannelFlag, {1, -5, 0}, {0, 0, 0}, {0, 1, 0},
                                                       {0, 0, 1}, thresholds, nullptr, axes, &centre);

        check.expect(plain[0].left != plain[0].right &&
                         std::fabs(centred[0].left - centred[0].right) < kCentredDifferenceLimit,
                     "SA-006 a type-0 group insert with scale 0 centres a positioned source (" +
                         std::to_string(plain[0].left) + "/" + std::to_string(plain[0].right) + " -> " +
                         std::to_string(centred[0].left) + "/" + std::to_string(centred[0].right) + ")");

        const auto labyrinth = system.sceneMixResource(keyOf(library, "Tower_WaterLabyrinth.smx"));
        u32 bus = 0;
        std::array<f32, 6> words{};

        if (labyrinth) {
            for (const auto& group : labyrinth->groups) {
                for (const auto& insert : group.inserts) {
                    if (group.defined && insert.type == kVolume3dGroupInsertType &&
                        insert.data.size() == kVolume3dGroupInsertWords) {
                        bus = group.id;
                        for (size_t i = 0; i < kVolume3dGroupInsertWords; i++) {
                            words[i] = std::bit_cast<f32>(insert.data[i]);
                        }
                    }
                }
            }
        }

        // a positioned set on that bus (or below it) whose 3D volume has no curve
        u32 setKey = 0;
        for (const auto& archive : library.archives()) {
            for (const LyN::BigFile::Entry& entry : archive->entries()) {
                if (setKey || entry.name.size() < kExtensionLength ||
                    entry.name.substr(entry.name.size() - kExtensionLength) != ".set")
                    continue;

                const auto candidate = system.set(entry.key);
                const LyN::Sound::Insert* volume3dInsert =
                    candidate ? candidate->insert(LyN::Sound::Insert::kVolume3d) : nullptr;
                bool audible = false;  // loud enough between mid and far to see a change

                if (candidate && volume3dInsert && candidate->playMode == 0 && !candidate->files.empty()) {
                    LyN::Sound::PlayParams probe;
                    probe.positioned = true;
                    probe.position = {volume3dInsert->volume3d.range[0][1] +
                                          kBetweenMidAndFar * (volume3dInsert->volume3d.range[0][2] -
                                                               volume3dInsert->volume3d.range[0][1]),
                                      0, 0};

                    const auto probeId = system.play(entry.key, setType, probe);
                    frames(system, kSettleFrames);

                    audible = probeId && levelOf(system, probeId) > kAudibleLevel;
                    if (probeId) system.destroy(probeId);

                    frames(system, kProbeSettleFrames);
                }

                if (audible && volume3dInsert && (volume3dInsert->volume3d.flags & kVolume3dCurveFlagBit) &&
                    !volume3dInsert->volume3d.curves[0] &&
                    (candidate->group == bus || candidate->group == kBelowLabyrinthBusFirst ||
                     candidate->group == kBelowLabyrinthBusSecond) &&
                    candidate->playMode == 0 && !candidate->files.empty() && candidate->fileDescs[0].delay == 0 &&
                    volume3dInsert->volume3d.range[0][2] > volume3dInsert->volume3d.range[0][1] + kMinimumSpan)
                    setKey = entry.key;
            }
        }

        check.expect(bus == kWaterLabyrinthBus && setKey != 0,
                     "SA-006 Tower_WaterLabyrinth has its type-2 insert on bus 15, and a 3D set plays below it");
        if (bus && setKey) {
            const auto set = system.set(setKey);
            const LyN::Sound::Volume3d& volume3d = set->insert(LyN::Sound::Insert::kVolume3d)->volume3d;
            LyN::Sound::PlayParams params;

            params.positioned = true;

            // between mid and far
            const f32 distance =
                volume3d.range[0][1] + kBetweenMidAndFar * (volume3d.range[0][2] - volume3d.range[0][1]);
            params.position = {distance, 0, 0};

            const auto setId = system.play(setKey, setType, params);
            frames(system, kSettleFrames);

            const LyN::Sound::Millibel before = levelOf(system, setId);
            const LyN::Sound::Millibel busBefore = system.busLevel(set->group);
            const auto mixId = system.play(keyOf(library, "Tower_WaterLabyrinth.smx"), mixType);

            frames(system, kSettleFrames);
            const f32 weight = system.voices(mixId).empty() ? 0.0f : system.voices(mixId).front().weight;

            LyN::Sound::Volume3dScale scale{words[0], words[1], words[2], words[3], weight};
            const LyN::Sound::Millibel delta =
                LyN::Sound::attenuationAxis(volume3d, 0, distance, 1.0f, nullptr, &scale) -
                LyN::Sound::attenuationAxis(volume3d, 0, distance);
            const LyN::Sound::Millibel busDelta = system.busLevel(set->group) - busBefore;

            check.expect(weight > 0.99f && delta != 0 && levelOf(system, setId) - before == delta + busDelta,
                         "SA-006 a type-2 group insert stretches the 3D law of a set on its bus: " +
                             std::to_string(before) + " -> " + std::to_string(levelOf(system, setId)) + " mB (" +
                             std::to_string(delta) + " from the law, " + std::to_string(busDelta) + " from the bus)");

            system.destroy(mixId);
            system.destroy(setId);
            frames(system, kSettleFrames);
        }
    }

    // ---- SA-009: the Doppler insert (0x5F44E0) ----
    {
        const u32 helicopter = keyOf(library, "GPE_Helicopter_Lp.set");
        const auto set = system.set(helicopter);
        const LyN::Sound::Insert* doppler = set ? set->insert(LyN::Sound::Insert::kDoppler) : nullptr;

        check.expect(doppler != nullptr, "SA-009 the helicopter loop carries a Doppler insert");
        if (doppler) {
            LyN::Sound::PlayParams params;
            params.positioned = true;
            params.position = {kDopplerStartX, 0, 0};

            const auto helicopterId = system.play(helicopter, setType, params);
            frames(system, kDopplerRestFrames);

            const f32 restPitch = system.voices(helicopterId).front().pitch;
            f32 x = kDopplerStartX;
            for (int i = 0; i < kDopplerSteps; i++) {  // 2 m a frame toward the listener: 120 m/s
                x -= kDopplerStepPerFrame;
                system.setPosition(helicopterId, {x, 0, 0});
                system.update(kFrame);
            }

            const f32 movingPitch = system.voices(helicopterId).front().pitch;
            const f32 length = x;
            const f32 along = kDopplerClosingSpeed * length;  // (micro velocity - source velocity) . (source - micro)
            f32 factor;

            if (doppler->dopplerCurve) {
                factor = system.curve(doppler->dopplerCurve)->evaluate(along / length);
            } else {
                factor = doppler->dopplerFactor * (along / (length * kDopplerSpeedDivisor)) + 1.0f;
                factor = std::min(std::max(factor, doppler->dopplerMin), doppler->dopplerMax);
            }

            check.expect(std::fabs(movingPitch / restPitch - factor) < kDopplerTolerance && factor != 1.0f,
                         "SA-009 a helicopter closing at 120 m/s is heard at the Doppler pitch: x" +
                             std::to_string(movingPitch / restPitch) + " (the insert: x" + std::to_string(factor) +
                             ")");

            system.destroy(helicopterId);
            frames(system, kSettleFrames);
        }
    }

    // ---- SA-009: the cone insert (0x5F5890, 0x5F5AD0) ----
    {
        u32 coneSet = 0;
        for (const char* name :
             {"Amb_Sfx_Neon_Buzz_Lp_01.set", "Amb_Sfx_Neon_Buzz_Lp_02.set", "Amb_Sfx_WaterStream_Sink.set"}) {
            const auto candidate = system.set(keyOf(library, name));
            if (!coneSet && candidate && candidate->insert(LyN::Sound::Insert::kCone)) coneSet = keyOf(library, name);
        }

        check.expect(coneSet != 0, "SA-009 a neon buzz carries a cone insert");
        if (coneSet) {
            const auto set = system.set(coneSet);
            const LyN::Sound::Insert& cone = *set->insert(LyN::Sound::Insert::kCone);
            const Gear::Vec3 orientation{cone.coneOrientation[0], cone.coneOrientation[1], cone.coneOrientation[2]};
            const Gear::Vec3 axis = orientation * (1.0f / Gear::length(orientation));
            LyN::Sound::PlayParams params;

            params.positioned = true;
            params.position = {0, 0, 0};

            const auto coneId = system.play(coneSet, setType, params);

            LyN::Sound::Listener ahead;
            ahead.position = axis * kConeListenerDistance;
            system.setListener(ahead);
            frames(system, kSettleFrames);
            const auto front = system.voices(coneId).front();

            LyN::Sound::Listener behind;
            behind.position = axis * -kConeListenerDistance;
            system.setListener(behind);
            frames(system, kSettleFrames);
            const auto back = system.voices(coneId).front();

            const auto volume = cone.coneVolumeCurve ? system.curve(cone.coneVolumeCurve) : nullptr;
            const LyN::Sound::Millibel inside =
                volume ? LyN::Sound::roundAway(volume->evaluate(volume->minX) * kMillibelsPerDecibel) : 0;
            const LyN::Sound::Millibel outside =
                volume ? LyN::Sound::roundAway(volume->evaluate(volume->maxX) * kMillibelsPerDecibel)
                       : kConeBehindLevel;

            check.expect(front.userVolume - back.userVolume == inside - outside && inside != outside,
                         "SA-009 the cone is " + std::to_string(inside) + " mB inside and " + std::to_string(outside) +
                             " mB behind its axis (measured " + std::to_string(front.userVolume) + " / " +
                             std::to_string(back.userVolume) + ")");

            system.setListener(LyN::Sound::Listener{});
            system.destroy(coneId);
            frames(system, kSettleFrames);
        }
    }

    // ---- SA-008: user-insert targets 5..8 (the sends) and 3 (a pan coordinate), 0x5CB710 ----
    {
        const u32 choir = keyOf(library, "Music_Radio_Choir_Rd.set");
        const auto set = system.set(choir);
        const LyN::Sound::Insert* sendInsert = nullptr;

        if (set) {
            for (const LyN::Sound::Insert& insert : set->inserts) {
                if (insert.isUser() && insert.userTarget() == kUserTargetAuxSend0) sendInsert = &insert;
            }
        }

        check.expect(sendInsert != nullptr, "SA-008 the choir radio has a user insert on aux send 0 (target 5)");
        if (sendInsert) {
            const auto curve = system.curve(sendInsert->curveKey);
            const auto choirId = system.play(choir, setType);
            frames(system, kProbeSettleFrames);
            const f32 earlySend = system.voices(choirId).front().wetSend;

            // 5 s: the insert's clock starts at the curve's first x (0x5CC160 clamps it) and runs on
            const int count = kSendFrames;
            f32 clock = 0;
            for (int i = 2; i < count; i++) {
                system.update(kFrame);
            }

            clock = std::min(std::max(0.0f, curve->minX), curve->maxX);
            for (int i = 0; i < count; i++) clock += kFrame;  // the insert's clock, as it accumulates it

            const f32 lateSend = system.voices(choirId).front().wetSend;
            const LyN::Sound::Millibel curveLevel = LyN::Sound::roundAway(
                curve->evaluate(std::min(std::max(clock, curve->minX), curve->maxX)) * kMillibelsPerDecibel);

            check.expect(earlySend > 0 &&
                             std::fabs(lateSend / earlySend - LyN::Sound::mbToLinear(LyN::Sound::clampMb(curveLevel))) <
                                 kSendRelativeTolerance * (lateSend / earlySend + kSendEpsilon) +
                                     kSendAbsoluteTolerance,
                         "SA-008 the send follows the insert's curve: x" + std::to_string(lateSend / earlySend) +
                             " after 5 s, the curve's " + std::to_string(curveLevel) + " mB is x" +
                             std::to_string(LyN::Sound::mbToLinear(LyN::Sound::clampMb(curveLevel))));

            system.destroy(choirId);
            frames(system, kSettleFrames);
        }

        // target 3 on a set with no pan insert: a whisper at coordinate -1 is heard on the left only
        const u32 whisper = keyOf(library, "Amb_Sfx_Whisper_Child1_Rd.set");
        const auto whisperId = system.play(whisper, setType);
        LyN::Sound::System::VoiceInfo whisperVoice;
        bool heard = false;

        for (int i = 0; i < kWhisperFrames && !heard; i++) {  // its first file starts after a delay of 3 s
            system.update(kFrame);
            const auto voices = system.voices(whisperId);
            if (!voices.empty() && voices.front().level > LyN::Sound::kSilence) {
                whisperVoice = voices.front();
                heard = true;
            }
        }

        check.expect(
            heard && whisperVoice.left > kPanSideLimit && whisperVoice.right < whisperVoice.left * kPanSideLimit,
            "SA-008 a user insert's pan coordinate -1 puts a set with no pan insert on the left speaker only (" +
                std::to_string(whisperVoice.left) + " / " + std::to_string(whisperVoice.right) + ")");

        system.destroy(whisperId);
        frames(system, kSettleFrames);
    }

    std::printf(check.failures ? "mixer self-test FAILED\n" : "mixer self-test passed\n");
    return check.failures ? 1 : 0;
}
