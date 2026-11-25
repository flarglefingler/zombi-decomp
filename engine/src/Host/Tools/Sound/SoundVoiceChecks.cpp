// zd_sound --selftest-voices: SLib's voices (the config keys, the urgent fade of a stolen set, the polyphony budget,
// the stream queue, the emulation, SLib's wall clock and an instance's playback clock) played through
// LyN::Sound::System with the shipped data, against the numbers the exe's code gives (the address in each line).
// Every scenario is a block of selfTestVoices, run in order; each names the gap it closes (docs/sound_audit/gaps.md,
// areas E and F: SA-020, SA-023, SA-032, SA-033) and without the change its line fails. The declaration is in
// SoundVoiceChecks.h.
// Was: sound_voices_check.cpp.
#include "Tools/Sound/SoundVoiceChecks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "Sound/SLib/Mixer/Volume.h"

namespace {

constexpr float kFrame = 1.0f / 60.0f;

// Frames a second, as the headless modes pull the audio (one update and one frame's audio each)
constexpr int kFramesPerSecond = 60;

// How many frames let a stopped set's voices play out their ramp, and a few frames in general
constexpr int kFewFrames = 3;
constexpr int kRampOutFrames = 6;

// The length of the ".set" suffix that picks the sets out of the archives' entries
constexpr size_t kSetSuffixLength = 4;

// The set flag of the ambience beds, which keeps a set out of the emulation (0x5C8CC0)
constexpr int kSetFlagNeverEmulated = 0x2000;

// pickPlain's upper bound on the first file's length: none by default, and the bound under which "a set that plays out
// its one file at once" is asked for
constexpr float kNoMaximumSeconds = 1.0e9f;
constexpr float kBoundedMaximumSeconds = 1.0e8f;

// The set kinds the scenarios ask for: the plain kinds play their first file with no limit of their own
// (playMode 0 or 1)
constexpr u32 kHighestPlainPlayMode = 1;
constexpr u32 kLimitStealsOldest = 2;  // playingLimitation 2: the limit steals the oldest play

// The scenarios' set lengths in seconds
constexpr float kStealingSetSeconds = 2.0f;  // a stealing set's first file is at least this long
constexpr float kBudgetSetSeconds = 3.0f;  // the polyphony budget: a long mono set
constexpr float kStreamedSetSeconds = 3.0f;  // a streamed set
constexpr float kEmulationSetSeconds = 4.0f;  // the emulation: a long set
constexpr float kFlaggedSetSeconds = 4.0f;  // a long set with the flag 0x2000
constexpr float kStartDelaySetSeconds = 1.0f;  // the start delay
constexpr float kClockSetSeconds = 3.0f;  // the playback clock
constexpr float kShortSetMinSeconds = 0.5f;  // a short set that plays out its one file at once
constexpr float kShortSetMaxSeconds = 2.0f;

// The shipped default.cfg (0x5D0C70 reads the keys): SLib's config of the shipped data
constexpr u32 kShippedUrgentFadeOutFrames = 2;
constexpr u32 kShippedPolyphonyThreshold = 90;
constexpr u32 kShippedMaxStreams = 10;
constexpr i32 kShippedEmulationThreshold = -6500;
constexpr u32 kShippedProjectOptions = 1;
constexpr u32 kShippedOcclusionInitFreq = 402;
constexpr u32 kShippedOcclusionInitUpdatePeriod = 4;
constexpr u32 kShippedAutoSwitchCurveKey = 0xB0D0449D;
constexpr u32 kShippedMemorySizeTotal = 40000000;

// The exe's defaults when a key is not in the file (0x5D0C70)
constexpr u32 kDefaultUrgentFadeOutFrames = 4;
constexpr u32 kDefaultPolyphonyThreshold = 96;
constexpr u32 kDefaultMaxStreams = 8;
constexpr i32 kDefaultEmulationThreshold = -9000;
constexpr u32 kDefaultOcclusionInitFreq = 800;
constexpr u32 kDefaultOcclusionInitUpdatePeriod = 20;
constexpr u32 kDefaultMemorySizeTotal = 0xA00000;  // 10 MB
constexpr u32 kDefaultMemorySizePrefetch = 0x400000;  // 4 MB (also the shipped value: the key is not in the file)

// The scaled keys of the test config text: the frequency is clamped to 50..
constexpr u32 kClampedOcclusionInitFreq = 50;

// The urgent fade (0x5C8500): the register steps by a 2^n-th of the way to silence, n = SND_UrgentFadeOutFrames (2)
constexpr int kUrgentFadeStepDivisor = 4;
constexpr int kUrgentFadeUpdates = 5;  // the updates the scenario watches

// The polyphony budget scenario: plays asked for, past the budget of SND_PolyphonyThreshold[PC] channels
constexpr int kBudgetPlays = 120;

// The stream queue scenario: streams at once, past SND_MaxStream[PC] = 10 (0x5D4790)
constexpr int kStreamPlays = 14;

// The emulation scenario: a level under the threshold (-6500 mB), then the frames of one second of
// SND_VirtualizationTime
constexpr LyN::Sound::Millibel kUnderThresholdLevel = -7500;
constexpr int kEmulationEarlyFrames = 20;  // still inside the first second
constexpr int kEmulationLateFrames = 50;  // past it
constexpr int kFlaggedFrames = 80;  // the flagged set is heard after this many updates under the threshold

// The wall clock scenario: a start delay of 0.5 s starts after 30..32 updates at 60 a second, 5..7 at 0.1 s of wall
// clock
constexpr int kStartGuardUpdates = 200;
constexpr int kSteadyUpdatesMin = 30;
constexpr int kSteadyUpdatesMax = 32;
constexpr int kSlowUpdatesMin = 5;
constexpr int kSlowUpdatesMax = 7;

// The playback clock scenario
constexpr int kIdleUpdates = 30;  // updates alone play nothing
constexpr int kPlayedSeconds = 1;  // seconds of audio pulled before the clock is read
constexpr int kHeldFrames = 30;  // audio pulled while paused
constexpr int kPlayedOutSeconds = 3;  // the audio pulled for longer than the sound
constexpr float kClockTolerance = 0.02f;
constexpr float kPlayedOutMinimum = 0.4f;
constexpr int kSceneMixFrames = 400;  // updates after a scene mix is stopped

// Every scenario plays real sets through snd::System, one update at a time, and compares what the system holds with
// the number the exe's code gives (the address in the line). Each names the gap it closes (docs/sound_audit/gaps.md,
// areas E and F); without the change its line fails.
struct Check {
    int failures = 0;

    void expect(bool ok, const std::string& what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
        if (!ok) failures++;
    }
};

// The shipped sets by name, once each
std::vector<std::pair<std::string, u32>> shippedSets(const LyN::BigFile::Library& library) {
    std::vector<std::pair<std::string, u32>> sets;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() > kSetSuffixLength &&
                entry.name.substr(entry.name.size() - kSetSuffixLength) == ".set")
                sets.push_back({entry.name, entry.key});
        }
    }

    std::sort(sets.begin(), sets.end());
    sets.erase(std::unique(sets.begin(), sets.end()), sets.end());

    return sets;
}

u32 keyOf(const LyN::BigFile::Library& library, const std::string& name) {
    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name == name) return entry.key;
        }
    }

    return 0;
}

// The seconds of the set's first file, 0 when it plays no wave first
float firstFileSeconds(LyN::Sound::System& system, const LyN::Sound::SoundSet& set, u32* channels = nullptr) {
    if (set.fileCount == 0 || set.files.empty() || set.fileTypes.empty() ||
        set.fileTypes[0] != u32(LyN::Sound::SlibType::Wave))
        return 0;

    const LyN::Sound::WaveFormat* format = system.waveFormat(set.files[0]);

    if (!format || format->sampleRate == 0) return 0;
    if (channels) *channels = format->channels;

    return float(format->frames()) / float(format->sampleRate);
}

// The first set (by name) of the plain kind a scenario needs: no limit of its own, no category, a mode that plays its
// first file, and at least `seconds` of it. `channels` 0: any
std::pair<std::string, u32> pickPlain(const LyN::BigFile::Library& library, LyN::Sound::System& system, float seconds,
                                      u32 channels, float atMostSeconds = kNoMaximumSeconds) {
    for (const auto& [name, key] : shippedSets(library)) {
        const auto set = system.set(key);

        if (!set || set->playingLimitation != 0 || set->category != 0 || set->playMode > kHighestPlainPlayMode ||
            (set->flags & kSetFlagNeverEmulated))
            continue;

        // (a set that plays out its one file at once)
        if (atMostSeconds < kBoundedMaximumSeconds &&
            (set->fileCount != 1 || set->fileDescs.empty() || set->fileDescs[0].loop() ||
             set->fileDescs[0].delay != 0.0f || set->fileDescs[0].deltaDelay != 0.0f))
            continue;

        u32 fileChannels = 0;
        const float length = firstFileSeconds(system, *set, &fileChannels);

        if (length < seconds || length > atMostSeconds || (channels && fileChannels != channels)) continue;

        return {name, key};
    }

    return {"", 0};
}

// A set whose limit steals the oldest play (limitation 2) after one
std::pair<std::string, u32> pickStealing(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    for (const auto& [name, key] : shippedSets(library)) {
        const auto set = system.set(key);

        if (!set || set->playingLimitation != kLimitStealsOldest || set->playingMax != 1 || set->category != 0 ||
            set->playMode > kHighestPlainPlayMode)
            continue;
        if (firstFileSeconds(system, *set) < kStealingSetSeconds) continue;

        return {name, key};
    }

    return {"", 0};
}

LyN::Sound::Millibel levelOf(const LyN::Sound::System& system, LyN::Sound::System::InstanceId id) {
    for (const auto& voice : system.voices(id)) {
        if (!voice.snapshot) return voice.level;
    }

    return LyN::Sound::kSilence - 1;  // no voice
}

// One update and the frame's audio pulled, as the headless modes do
void frame(LyN::Sound::System& system, float wallDt = -1.0f) {
    system.update(kFrame, wallDt);

    std::vector<float> pcm(size_t(system.outputRate() / kFramesPerSecond) * 2);

    system.render(pcm.data(), u32(pcm.size() / 2));
}

}  // namespace

// One scenario per block, in order: the config keys, the urgent fade, the polyphony budget, the stream queue, the
// emulation (with and without the flag 0x2000), the wall clock and the playback clock. Cut into one function per
// scenario the compiler lays this out differently (cleanup_asm_compare.py: the stack frame, the inlining and some
// compares differ), so it stays whole.
int selfTestVoices(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    Check check;

    // ---- SA-023: default.cfg, every key the exe reads (0x5D0C70), against the shipped file and the exe's defaults ----
    {
        const LyN::Sound::Config& shipped = system.config();

        check.expect(shipped.urgentFadeOutFrames == kShippedUrgentFadeOutFrames,
                     "default.cfg: SND_UrgentFadeOutFrames 2 (0x5D0C70 -> SLib +0x3C)");
        check.expect(shipped.polyphonyThreshold == kShippedPolyphonyThreshold,
                     "default.cfg: SND_PolyphonyThreshold[PC] 90");
        check.expect(shipped.maxStreams == kShippedMaxStreams, "default.cfg: SND_MaxStream[PC] 10");
        check.expect(shipped.emulationThreshold == kShippedEmulationThreshold,
                     "default.cfg: SND_EmulationThreshold -6500");
        check.expect(shipped.projectOptions == kShippedProjectOptions,
                     "default.cfg: SND_ProjectOptions 1 (the emulation on, no clustering)");
        check.expect(shipped.occlusionInitFreq == kShippedOcclusionInitFreq &&
                         shipped.occlusionInitUpdatePeriod == kShippedOcclusionInitUpdatePeriod,
                     "default.cfg: SND_OcclusionInitFreq 402, SND_OcclusionInitUpdatePeriod 4");
        check.expect(shipped.autoSwitchCurveKey == kShippedAutoSwitchCurveKey,
                     "default.cfg: SND_AutoSwitchCurveKey B0D0449D");
        check.expect(shipped.virtualizationTime == 1.0f, "SND_VirtualizationTime is not in the file: the exe's 1.0 s");
        check.expect(
            shipped.memorySizeTotal == kShippedMemorySizeTotal &&
                shipped.memorySizePrefetch == kDefaultMemorySizePrefetch,
            "default.cfg: SND_MemorySize[Total][PC] 40000000; [Prefetch][PC] is not in the file: the exe's 4 MB");

        const LyN::Sound::Config exeDefaults = LyN::Sound::parseConfig("");

        check.expect(
            exeDefaults.urgentFadeOutFrames == kDefaultUrgentFadeOutFrames &&
                exeDefaults.polyphonyThreshold == kDefaultPolyphonyThreshold &&
                exeDefaults.maxStreams == kDefaultMaxStreams &&
                exeDefaults.emulationThreshold == kDefaultEmulationThreshold &&
                exeDefaults.occlusionInitFreq == kDefaultOcclusionInitFreq &&
                exeDefaults.occlusionInitUpdatePeriod == kDefaultOcclusionInitUpdatePeriod &&
                exeDefaults.virtualizationTime == 1.0f && exeDefaults.micAccMax == 10.0f &&
                exeDefaults.rolloff == 1.0f && exeDefaults.doppler == 1.0f &&
                exeDefaults.filterResonanceFactor == 1.0f && exeDefaults.memorySizeTotal == kDefaultMemorySizeTotal &&
                exeDefaults.memorySizePrefetch == kDefaultMemorySizePrefetch && exeDefaults.projectOptions == 0,
            "no keys: the exe's defaults (0x5D0C70: 4 frames, 96 channels, 8 streams, -9000 mB, 800 Hz / 20, 10 m/s2, 10 MB / 4 MB)");

        const LyN::Sound::Config scaled = LyN::Sound::parseConfig(
            "SND_Rolloff = 150\nSND_Doppler = 25\nSND_VirtualizationTime = 250\nSND_MicAccMax = 2000\n"
            "SND_FilterResonanceFactor = 5\nSND_UrgentFadeOutFrames = 0\nSND_OcclusionInitFreq = 10\n");

        check.expect(
            scaled.rolloff == 1.5f && scaled.doppler == 0.25f && scaled.virtualizationTime == 2.5f &&
                scaled.micAccMax == 20.0f && scaled.filterResonanceFactor == 0.7f && scaled.urgentFadeOutFrames == 0 &&
                scaled.occlusionInitFreq == kClampedOcclusionInitFreq,
            "the scaled keys read as hundredths, the resonance clamped to 0.7..10, the frequency to 50..: 1.5, 0.25, 2.5 s, 20, 0.7");
    }

    // ---- SA-023: the urgent fade of a stolen set (0x5C8500, 0x5C8A20's end) ----
    {
        const auto [name, key] = pickStealing(library, system);

        check.expect(key != 0, "a set that steals its oldest play after one is shipped: " + name);
        if (key) {
            const auto stolen = system.play(key, u32(LyN::Sound::SlibType::Set));

            for (int i = 0; i < kFewFrames; i++) frame(system);

            const LyN::Sound::Millibel before = levelOf(system, stolen);
            const LyN::Sound::Millibel committed = system.committedVolume(stolen);
            const LyN::Sound::System::InstanceId stealing =
                system.play(key, u32(LyN::Sound::SlibType::Set));  // steals a

            // 0x5C8500: the step is a 2^n-th of the way to -10000 (n = SND_UrgentFadeOutFrames, 2); the register takes it, then twice
            // it, then four times it (0x5C8A20), and the set goes when the register is below -10000: the fourth update
            const int step = std::min(std::max((int(LyN::Sound::kSilence) - int(committed)) / kUrgentFadeStepDivisor,
                                               int(LyN::Sound::kSilence)),
                                      -1);
            std::vector<LyN::Sound::Millibel> levels;
            std::vector<bool> alive;

            for (int i = 0; i < kUrgentFadeUpdates; i++) {
                frame(system);
                levels.push_back(levelOf(system, stolen));
                alive.push_back(system.playing(stolen));
            }

            check.expect(stealing != 0 && system.playing(stealing), "the stealing play starts");
            check.expect(alive[0] && alive[1] && alive[2],
                         "the stolen set is not cut: it plays on for three updates (0x5C8500)");
            check.expect(!alive[3], "and ends on the fourth, when its register is below -10000 (0x5C8A20)");

            const bool takesSteps = levels[0] == LyN::Sound::clampMb(i64(before) + step) &&
                                    levels[1] == LyN::Sound::clampMb(i64(before) + 2 * step) &&
                                    levels[2] == LyN::Sound::clampMb(i64(before) + 4 * step);

            check.expect(takesSteps, "its level takes one, two and four times the step: " + std::to_string(before) +
                                         " mB, " + std::to_string(levels[0]) + ", " + std::to_string(levels[1]) + ", " +
                                         std::to_string(levels[2]) + " (step " + std::to_string(step) + ")");

            // another steal while the first fades: the fading set no longer counts, so the new one steals the live one
            system.stop(stealing);
            for (int i = 0; i < kFewFrames; i++) frame(system);
        }
    }

    // ---- SA-023: the polyphony budget (0x5E7AE0 -> 0x5D18B0: the channels of the platform voices, SND_PolyphonyThreshold[PC]) ----
    {
        const auto [name, key] = pickPlain(library, system, kBudgetSetSeconds, 1);

        check.expect(key != 0, "a long mono set without limits is shipped: " + name);
        if (key) {
            system.worldReinit();  // (every instance destroyed: the budget is empty)
            for (int i = 0; i < kRampOutFrames; i++) frame(system);

            std::vector<LyN::Sound::System::InstanceId> ids;
            int refused = 0;

            for (int i = 0; i < kBudgetPlays; i++) {
                const auto id = system.play(key, u32(LyN::Sound::SlibType::Set));

                if (id)
                    ids.push_back(id);
                else
                    refused++;
            }

            frame(system);

            const u32 limit = system.config().polyphonyThreshold;

            check.expect(ids.size() == limit, "of 120 plays of a mono set " + std::to_string(ids.size()) +
                                                  " get a voice: the budget is " + std::to_string(limit) + " channels");
            check.expect(refused == int(kBudgetPlays - limit),
                         "the others are refused, none steals (a set's voice carries priority 0)");

            // one set let go frees its channel: stopped, and its voice played out the ramp
            system.stop(ids.front());
            for (int i = 0; i < kFewFrames; i++) frame(system);

            const auto again = system.play(key, u32(LyN::Sound::SlibType::Set));

            check.expect(again != 0, "a channel freed by a stop is taken by the next play");

            const auto over = system.play(key, u32(LyN::Sound::SlibType::Set));

            check.expect(over == 0, "and the budget is full again");
            for (auto id : ids) system.stop(id);
            if (again) system.stop(again);
            for (int i = 0; i < kRampOutFrames; i++) frame(system);
        }
    }

    // ---- SA-032: SND_MaxStream[PC] sizes the exe's read-request queue (0x5D4790), it is not a limit on the streams ----
    {
        std::pair<std::string, u32> streamed{"", 0};

        for (const auto& [name, key] : shippedSets(library)) {
            const auto set = system.set(key);

            if (!set || set->playingLimitation != 0 || set->category != 0 || set->playMode > kHighestPlainPlayMode ||
                set->fileCount == 0)
                continue;
            if (set->files.empty() || set->fileTypes.empty() || set->fileTypes[0] != u32(LyN::Sound::SlibType::Wave))
                continue;

            const auto location = library.find(set->files[0]);

            if (!location || location->archive->path().filename().string().rfind("SndStream_", 0) != 0) continue;
            if (firstFileSeconds(system, *set) < kStreamedSetSeconds) continue;

            streamed = {name, key};

            break;
        }

        check.expect(streamed.second != 0, "a set streamed from a SndStream archive is shipped: " + streamed.first);
        if (streamed.second) {
            system.worldReinit();
            for (int i = 0; i < kRampOutFrames; i++) frame(system);

            std::vector<LyN::Sound::System::InstanceId> ids;

            for (int i = 0; i < kStreamPlays; i++) {
                if (const auto id = system.play(streamed.second, u32(LyN::Sound::SlibType::Set))) ids.push_back(id);
            }

            frame(system);
            check.expect(ids.size() == kStreamPlays && system.streamCount() == kStreamPlays,
                         "14 streams at once, past SND_MaxStream[PC] = 10: all play (" +
                             std::to_string(system.streamCount()) + " streams)");
            for (auto id : ids) system.stop(id);
            for (int i = 0; i < kRampOutFrames; i++) frame(system);
        }
    }

    // ---- SA-023: the emulation (0x5C8CC0): a set below the threshold for SND_VirtualizationTime stops being rendered ----
    {
        const auto [name, key] = pickPlain(library, system, kEmulationSetSeconds, 0);

        check.expect(key != 0, "a long set without limits is shipped: " + name);
        if (key) {
            system.worldReinit();
            for (int i = 0; i < kRampOutFrames; i++) frame(system);

            const auto id = system.play(key, u32(LyN::Sound::SlibType::Set));

            frame(system);
            frame(system);

            // a level of -7500 mB, under the threshold, over silence
            system.setVolume(id, kUnderThresholdLevel - levelOf(system, id));

            auto gain = [&] {
                for (const auto& voice : system.voices(id)) {
                    if (!voice.snapshot) return voice.left + voice.right;
                }

                return -1.0f;
            };

            for (int i = 0; i < kEmulationEarlyFrames; i++) frame(system);

            const float early = gain();

            for (int i = 0; i < kEmulationLateFrames; i++) frame(system);

            const float late = gain();

            check.expect(early > 0.0f,
                         "below the threshold the set still plays for the first second (the timer runs, 0x5C8CC0)");
            check.expect(late == 0.0f, "past SND_VirtualizationTime (1 s) it is emulated: its voice is silent");
            system.setVolume(id, 0);
            for (int i = 0; i < kFewFrames; i++) frame(system);
            check.expect(gain() > 0.0f, "back above the threshold it takes its voices again");
            system.stop(id);
            for (int i = 0; i < kRampOutFrames; i++) frame(system);
        }
    }

    // The set flag 0x2000 (the ambience beds) keeps a set out of the emulation (0x5C8CC0)
    {
        std::pair<std::string, u32> flagged{"", 0};

        for (const auto& [name, key] : shippedSets(library)) {
            const auto set = system.set(key);

            if (!set || set->playingLimitation != 0 || set->category != 0 || set->playMode > kHighestPlainPlayMode ||
                !(set->flags & kSetFlagNeverEmulated))
                continue;
            if (firstFileSeconds(system, *set) < kFlaggedSetSeconds) continue;

            flagged = {name, key};

            break;
        }

        check.expect(flagged.second != 0, "a long set with the flag 0x2000 is shipped: " + flagged.first);
        if (flagged.second) {
            system.worldReinit();
            for (int i = 0; i < kRampOutFrames; i++) frame(system);

            const auto id = system.play(flagged.second, u32(LyN::Sound::SlibType::Set));

            frame(system);
            frame(system);
            system.setVolume(id, kUnderThresholdLevel - levelOf(system, id));
            for (int i = 0; i < kFlaggedFrames; i++) frame(system);

            float gain = -1.0f;

            for (const auto& voice : system.voices(id)) {
                if (!voice.snapshot) gain = voice.left + voice.right;
            }

            check.expect(gain > 0.0f,
                         "flagged 0x2000 it is never emulated: still heard after 80 updates under the threshold");
            system.stop(id);
            for (int i = 0; i < kRampOutFrames; i++) frame(system);
        }
    }

    // ---- SA-033: SLib's wall clock (0x5C1EC0 -> +0x1834, 0x462670) against the frame time (+0x182C) ----
    {
        const auto [name, key] = pickPlain(library, system, kStartDelaySetSeconds, 0);

        check.expect(key != 0, "a set for the start delay is shipped: " + name);
        if (key) {
            auto updatesToStart = [&](float wallDt) {
                LyN::Sound::PlayParams deferred;
                deferred.deferred = true;

                const auto id = system.play(key, u32(LyN::Sound::SlibType::Set), deferred);

                system.startDelaySet(id, 0.5f);

                int updates = 0;

                while (updates < kStartGuardUpdates && system.voices(id).empty()) {
                    system.update(kFrame, wallDt);
                    updates++;
                }

                system.stop(id);
                for (int i = 0; i < kRampOutFrames; i++) frame(system);

                return updates;
            };

            const int steady = updatesToStart(-1.0f);
            const int slow = updatesToStart(0.1f);

            check.expect(steady >= kSteadyUpdatesMin && steady <= kSteadyUpdatesMax,
                         "a start delay of 0.5 s at 60 updates a second starts after " + std::to_string(steady) +
                             " updates (the wall clock is the frame time when none is given)");
            check.expect(slow >= kSlowUpdatesMin && slow <= kSlowUpdatesMax,
                         "the same delay on frames of 0.1 s of wall clock starts after " + std::to_string(slow) +
                             " updates: the delay is a wall-clock time, not a count of frames");
            system.update(kFrame, 0.25f);
            check.expect(system.frameTime() == kFrame && system.wallTime() == 0.25f,
                         "SLib's frame time (+0x182C) and its wall-clock time (+0x1834) are kept apart");
            system.update(kFrame);
            check.expect(system.wallTime() == kFrame,
                         "without a wall clock the engine's time is SLib's (the headless runs stay repeatable)");
        }
    }

    // ---- SA-020: an instance's playback clock (slib::ai vt+0x7C): the audio actually played, not the game's time ----
    {
        const auto [name, key] = pickPlain(library, system, kClockSetSeconds, 0);

        if (key) {
            const auto id = system.play(key, u32(LyN::Sound::SlibType::Set));

            for (int i = 0; i < kIdleUpdates; i++) system.update(kFrame);  // updates alone play nothing

            const auto idle = system.playPosition(id);

            check.expect(idle && *idle == 0.0f, "the clock stands at 0 while no audio is pulled: " + name);
            for (int i = 0; i < kFramesPerSecond * kPlayedSeconds; i++) {
                std::vector<float> pcm(system.outputRate() / kFramesPerSecond * 2);

                system.render(pcm.data(), u32(pcm.size() / 2));
            }

            const auto playing = system.playPosition(id);

            check.expect(playing && std::fabs(*playing - 1.0f) < kClockTolerance,
                         "one second of audio pulled: the clock reads 1.00 s (" +
                             std::to_string(playing ? *playing : -1.0f) + ")");
            system.pause(id);
            system.update(kFrame);
            for (int i = 0; i < kHeldFrames; i++) {
                std::vector<float> pcm(system.outputRate() / kFramesPerSecond * 2);

                system.render(pcm.data(), u32(pcm.size() / 2));
            }

            const auto held = system.playPosition(id);

            check.expect(held && playing && *held == *playing, "a paused instance's clock holds where it is");
            system.setOutputPresent(false);
            check.expect(!system.playPosition(id), "with no audio device there is no clock to follow");
            system.setOutputPresent(true);
            system.stop(id);
            for (int i = 0; i < kRampOutFrames; i++) frame(system);
        }

        // [I] a voice that has played out and that SLib has not let go yet (its instance ends at the next update) reads the
        // wave's length, not 0: a sound track whose cue outlasts its sound (the swamp's Sondra cinematic: 3.84 s of sound, a
        // 3.85 s cue) must not be put back to its start by the frame between the end and the update
        const auto [shortName, shortKey] = pickPlain(library, system, kShortSetMinSeconds, 0, kShortSetMaxSeconds);

        check.expect(shortKey != 0, "a short set without limits is shipped: " + shortName);
        if (shortKey) {
            const auto id = system.play(shortKey, u32(LyN::Sound::SlibType::Set));

            frame(system);
            // the audio pulled for longer than the sound, no update in between
            for (int i = 0; i < kFramesPerSecond * kPlayedOutSeconds; i++) {
                std::vector<float> pcm(system.outputRate() / kFramesPerSecond * 2);

                system.render(pcm.data(), u32(pcm.size() / 2));
            }

            const auto played = system.playPosition(id);

            check.expect(played && *played > kPlayedOutMinimum,
                         "a played-out voice reads the wave's length before the instance is let go: " + shortName +
                             " " + std::to_string(played ? *played : -1.0f) + " s");
            system.update(kFrame);
            check.expect(!system.playing(id) && !system.playPosition(id),
                         "and nothing once the update has let the instance go");
        }

        const u32 sceneMix = keyOf(library, "SMX_CINE.smx");

        if (sceneMix) {
            const auto id = system.play(sceneMix, u32(LyN::Sound::SlibType::SceneMix));

            check.expect(id != 0 && !system.playPosition(id),
                         "a scene mix has no clock (0x404A30): the tracks that play one run by dt");
            system.stop(id);
            for (int i = 0; i < kSceneMixFrames; i++) frame(system);
        }
    }

    // ---- OT-0224: a stop is a request (0x5D5560(2)), which the instance's turn in the next update runs (0x5D5500) ----
    {
        const auto [name, key] = pickPlain(library, system, kStartDelaySetSeconds, 0);

        check.expect(key != 0, "a set to stop is shipped: " + name);
        if (key) {
            const auto id = system.play(key, u32(LyN::Sound::SlibType::Set));

            frame(system);
            system.stop(id);
            check.expect(system.playing(id) && system.stopRequested(id),
                         "a stop only asks: the instance plays on until its turn in the next update");
            for (int i = 0; i < kRampOutFrames; i++) frame(system);
            check.expect(!system.playing(id), "and it is over once the update has run it");

            LyN::Sound::PlayParams deferred;
            deferred.deferred = true;

            const auto waiting = system.play(key, u32(LyN::Sound::SlibType::Set), deferred);

            system.stop(waiting);
            check.expect(system.playing(waiting) && system.voices(waiting).empty(),
                         "a deferred play stopped before its start waits for its turn, and never starts");
            frame(system);
            check.expect(!system.playing(waiting) && system.voices(waiting).empty(),
                         "its stop replaced the start: nothing played, the instance is over");
        }
    }

    std::printf("%d failures\n", check.failures);

    return check.failures ? 1 : 0;
}
