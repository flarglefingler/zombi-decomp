#include "Tools/Sound/SoundVoiceChecks.h"


#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "Sound/SLib/Mixer/Volume.h"

// SoundVoiceChecks (source): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   sound_voices_check.cpp        (no class of its own)

// Every scenario plays real sets through snd::System, one update at a time, and compares what the system holds with the number
// the exe's code gives (the address in the line). Each names the gap it closes (docs/sound_audit/gaps.md, areas E and F);
// without the change its line fails.
namespace {

constexpr float kFrame = 1.0f / 60.0f;

struct Check {
    int failures = 0;
    void expect(bool ok, const std::string& what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
        if (!ok) failures++;
    }
};

// The shipped sets by name, once each
std::vector<std::pair<std::string, u32>> shippedSets(const LyN::BigFile::Library& lib) {
    std::vector<std::pair<std::string, u32>> sets;
    for (const auto& archive : lib.archives())
        for (const LyN::BigFile::Entry& e : archive->entries())
            if (e.name.size() > 4 && e.name.substr(e.name.size() - 4) == ".set") sets.push_back({e.name, e.key});
    std::sort(sets.begin(), sets.end());
    sets.erase(std::unique(sets.begin(), sets.end()), sets.end());

    return sets;
}

u32 keyOf(const LyN::BigFile::Library& lib, const std::string& name) {
    for (const auto& archive : lib.archives())
        for (const LyN::BigFile::Entry& e : archive->entries())
            if (e.name == name) return e.key;
    return 0;
}

// The seconds of the set's first file, 0 when it plays no wave first
float firstFileSeconds(LyN::Sound::System& system, const LyN::Sound::SoundSet& set, u32* channels = nullptr) {
    if (set.fileCount == 0 || set.files.empty() || set.fileTypes.empty() ||
        set.fileTypes[0] != u32(LyN::Sound::SlibType::Wave))
        return 0;
    const LyN::Sound::WaveFormat* f = system.waveFormat(set.files[0]);
    if (!f || f->sampleRate == 0) return 0;
    if (channels) *channels = f->channels;

    return float(f->frames()) / float(f->sampleRate);
}

// The first set (by name) of the plain kind a scenario needs: no limit of its own, no category, a mode that plays its first
// file, and at least `seconds` of it. `channels` 0: any
std::pair<std::string, u32> pickPlain(const LyN::BigFile::Library& lib, LyN::Sound::System& system, float seconds,
                                      u32 channels, float atMostSeconds = 1.0e9f) {
    for (const auto& [name, key] : shippedSets(lib)) {
        const auto set = system.set(key);
        if (!set || set->playingLimitation != 0 || set->category != 0 || set->playMode > 1 || (set->flags & 0x2000))
            continue;

        // (a set that plays out its one file at once)
        if (atMostSeconds < 1.0e8f && (set->fileCount != 1 || set->fileDescs.empty() || set->fileDescs[0].loop() ||
                                       set->fileDescs[0].delay != 0.0f || set->fileDescs[0].deltaDelay != 0.0f))
            continue;
        u32 ch = 0;
        const float length = firstFileSeconds(system, *set, &ch);
        if (length < seconds || length > atMostSeconds || (channels && ch != channels)) continue;

        return {name, key};
    }

    return {"", 0};
}

// A set whose limit steals the oldest play (limitation 2) after one
std::pair<std::string, u32> pickStealing(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    for (const auto& [name, key] : shippedSets(lib)) {
        const auto set = system.set(key);
        if (!set || set->playingLimitation != 2 || set->playingMax != 1 || set->category != 0 || set->playMode > 1)
            continue;
        if (firstFileSeconds(system, *set) < 2.0f) continue;

        return {name, key};
    }

    return {"", 0};
}

LyN::Sound::Millibel levelOf(const LyN::Sound::System& system, LyN::Sound::System::InstanceId id) {
    for (const auto& v : system.voices(id))
        if (!v.snapshot) return v.level;
    return LyN::Sound::kSilence - 1;  // no voice
}

// One update and the frame's audio pulled, as the headless modes do
void frame(LyN::Sound::System& system, float wallDt = -1.0f) {
    system.update(kFrame, wallDt);
    std::vector<float> pcm(size_t(system.outputRate() / 60) * 2);
    system.render(pcm.data(), u32(pcm.size() / 2));
}

}  // namespace

int selfTestVoices(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    Check c;

    // ---- SA-023: default.cfg, every key the exe reads (0x5D0C70), against the shipped file and the exe's defaults ----
    {
        const LyN::Sound::Config& k = system.config();
        c.expect(k.urgentFadeOutFrames == 2, "default.cfg: SND_UrgentFadeOutFrames 2 (0x5D0C70 -> SLib +0x3C)");
        c.expect(k.polyphonyThreshold == 90, "default.cfg: SND_PolyphonyThreshold[PC] 90");
        c.expect(k.maxStreams == 10, "default.cfg: SND_MaxStream[PC] 10");
        c.expect(k.emulationThreshold == -6500, "default.cfg: SND_EmulationThreshold -6500");
        c.expect(k.projectOptions == 1, "default.cfg: SND_ProjectOptions 1 (the emulation on, no clustering)");
        c.expect(k.occlusionInitFreq == 402 && k.occlusionInitUpdatePeriod == 4,
                 "default.cfg: SND_OcclusionInitFreq 402, SND_OcclusionInitUpdatePeriod 4");
        c.expect(k.autoSwitchCurveKey == 0xB0D0449D, "default.cfg: SND_AutoSwitchCurveKey B0D0449D");
        c.expect(k.virtualizationTime == 1.0f, "SND_VirtualizationTime is not in the file: the exe's 1.0 s");
        c.expect(k.memorySizeTotal == 40000000 && k.memorySizePrefetch == 0x400000,
                 "default.cfg: SND_MemorySize[Total][PC] 40000000; [Prefetch][PC] is not in the file: the exe's 4 MB");
        const LyN::Sound::Config d = LyN::Sound::parseConfig("");
        c.expect(
            d.urgentFadeOutFrames == 4 && d.polyphonyThreshold == 96 && d.maxStreams == 8 &&
                d.emulationThreshold == -9000 && d.occlusionInitFreq == 800 && d.occlusionInitUpdatePeriod == 20 &&
                d.virtualizationTime == 1.0f && d.micAccMax == 10.0f && d.rolloff == 1.0f && d.doppler == 1.0f &&
                d.filterResonanceFactor == 1.0f && d.memorySizeTotal == 0xA00000 && d.memorySizePrefetch == 0x400000 &&
                d.projectOptions == 0,
            "no keys: the exe's defaults (0x5D0C70: 4 frames, 96 channels, 8 streams, -9000 mB, 800 Hz / 20, 10 m/s2, 10 MB / 4 MB)");
        const LyN::Sound::Config s = LyN::Sound::parseConfig(
            "SND_Rolloff = 150\nSND_Doppler = 25\nSND_VirtualizationTime = 250\nSND_MicAccMax = 2000\n"
            "SND_FilterResonanceFactor = 5\nSND_UrgentFadeOutFrames = 0\nSND_OcclusionInitFreq = 10\n");

        c.expect(
            s.rolloff == 1.5f && s.doppler == 0.25f && s.virtualizationTime == 2.5f && s.micAccMax == 20.0f &&
                s.filterResonanceFactor == 0.7f && s.urgentFadeOutFrames == 0 && s.occlusionInitFreq == 50,
            "the scaled keys read as hundredths, the resonance clamped to 0.7..10, the frequency to 50..: 1.5, 0.25, 2.5 s, 20, 0.7");
    }

    // ---- SA-023: the urgent fade of a stolen set (0x5C8500, 0x5C8A20's end) ----
    {
        const auto [name, key] = pickStealing(lib, system);
        c.expect(key != 0, "a set that steals its oldest play after one is shipped: " + name);
        if (key) {
            const auto a = system.play(key, u32(LyN::Sound::SlibType::Set));
            for (int i = 0; i < 3; i++) frame(system);
            const LyN::Sound::Millibel before = levelOf(system, a);
            const LyN::Sound::Millibel vol = system.committedVolume(a);
            const LyN::Sound::System::InstanceId b = system.play(key, u32(LyN::Sound::SlibType::Set));  // steals a

            // 0x5C8500: the step is a 2^n-th of the way to -10000 (n = SND_UrgentFadeOutFrames, 2); the register takes it, then twice
            // it, then four times it (0x5C8A20), and the set goes when the register is below -10000: the fourth update
            const int step = std::min(std::max((-10000 - int(vol)) / 4, -10000), -1);
            std::vector<LyN::Sound::Millibel> levels;
            std::vector<bool> alive;

            for (int i = 0; i < 5; i++) {
                frame(system);
                levels.push_back(levelOf(system, a));
                alive.push_back(system.playing(a));
            }

            c.expect(b != 0 && system.playing(b), "the stealing play starts");
            c.expect(alive[0] && alive[1] && alive[2],
                     "the stolen set is not cut: it plays on for three updates (0x5C8500)");
            c.expect(!alive[3], "and ends on the fourth, when its register is below -10000 (0x5C8A20)");
            const bool steps = levels[0] == LyN::Sound::clampMb(i64(before) + step) &&
                               levels[1] == LyN::Sound::clampMb(i64(before) + 2 * step) &&
                               levels[2] == LyN::Sound::clampMb(i64(before) + 4 * step);

            c.expect(steps, "its level takes one, two and four times the step: " + std::to_string(before) + " mB, " +
                                std::to_string(levels[0]) + ", " + std::to_string(levels[1]) + ", " +
                                std::to_string(levels[2]) + " (step " + std::to_string(step) + ")");

            // another steal while the first fades: the fading set no longer counts, so the new one steals the live one
            system.stop(b);
            for (int i = 0; i < 3; i++) frame(system);
        }
    }

    // ---- SA-023: the polyphony budget (0x5E7AE0 -> 0x5D18B0: the channels of the platform voices, SND_PolyphonyThreshold[PC]) ----
    {
        const auto [name, key] = pickPlain(lib, system, 3.0f, 1);
        c.expect(key != 0, "a long mono set without limits is shipped: " + name);
        if (key) {
            system.worldReinit();  // (every instance destroyed: the budget is empty)
            for (int i = 0; i < 6; i++) frame(system);
            std::vector<LyN::Sound::System::InstanceId> ids;
            int refused = 0;
            for (int i = 0; i < 120; i++) {
                const auto id = system.play(key, u32(LyN::Sound::SlibType::Set));
                if (id)
                    ids.push_back(id);
                else
                    refused++;
            }

            frame(system);
            const u32 limit = system.config().polyphonyThreshold;
            c.expect(ids.size() == limit, "of 120 plays of a mono set " + std::to_string(ids.size()) +
                                              " get a voice: the budget is " + std::to_string(limit) + " channels");
            c.expect(refused == int(120 - limit),
                     "the others are refused, none steals (a set's voice carries priority 0)");

            // one set let go frees its channel: stopped, and its voice played out the ramp
            system.stop(ids.front());
            for (int i = 0; i < 3; i++) frame(system);
            const auto again = system.play(key, u32(LyN::Sound::SlibType::Set));
            c.expect(again != 0, "a channel freed by a stop is taken by the next play");
            const auto over = system.play(key, u32(LyN::Sound::SlibType::Set));
            c.expect(over == 0, "and the budget is full again");
            for (auto id : ids) system.stop(id);
            if (again) system.stop(again);
            for (int i = 0; i < 6; i++) frame(system);
        }
    }

    // ---- SA-032: SND_MaxStream[PC] sizes the exe's read-request queue (0x5D4790), it is not a limit on the streams ----
    {
        std::pair<std::string, u32> streamed{"", 0};
        for (const auto& [name, key] : shippedSets(lib)) {
            const auto set = system.set(key);
            if (!set || set->playingLimitation != 0 || set->category != 0 || set->playMode > 1 || set->fileCount == 0)
                continue;
            if (set->files.empty() || set->fileTypes.empty() || set->fileTypes[0] != u32(LyN::Sound::SlibType::Wave))
                continue;
            const auto loc = lib.find(set->files[0]);
            if (!loc || loc->archive->path().filename().string().rfind("SndStream_", 0) != 0) continue;
            if (firstFileSeconds(system, *set) < 3.0f) continue;
            streamed = {name, key};

            break;
        }

        c.expect(streamed.second != 0, "a set streamed from a SndStream archive is shipped: " + streamed.first);
        if (streamed.second) {
            system.worldReinit();
            for (int i = 0; i < 6; i++) frame(system);
            std::vector<LyN::Sound::System::InstanceId> ids;
            for (int i = 0; i < 14; i++)
                if (const auto id = system.play(streamed.second, u32(LyN::Sound::SlibType::Set))) ids.push_back(id);
            frame(system);
            c.expect(ids.size() == 14 && system.streamCount() == 14,
                     "14 streams at once, past SND_MaxStream[PC] = 10: all play (" +
                         std::to_string(system.streamCount()) + " streams)");
            for (auto id : ids) system.stop(id);
            for (int i = 0; i < 6; i++) frame(system);
        }
    }

    // ---- SA-023: the emulation (0x5C8CC0): a set below the threshold for SND_VirtualizationTime stops being rendered ----
    {
        const auto [name, key] = pickPlain(lib, system, 4.0f, 0);
        c.expect(key != 0, "a long set without limits is shipped: " + name);
        if (key) {
            system.worldReinit();
            for (int i = 0; i < 6; i++) frame(system);
            const auto id = system.play(key, u32(LyN::Sound::SlibType::Set));
            frame(system);
            frame(system);

            // a level of -7500 mB, under the threshold, over silence
            system.setVolume(id, -7500 - levelOf(system, id));
            auto gain = [&] {
                for (const auto& v : system.voices(id))
                    if (!v.snapshot) return v.left + v.right;
                return -1.0f;
            };

            for (int i = 0; i < 20; i++) frame(system);
            const float early = gain();
            for (int i = 0; i < 50; i++) frame(system);
            const float late = gain();
            c.expect(early > 0.0f,
                     "below the threshold the set still plays for the first second (the timer runs, 0x5C8CC0)");
            c.expect(late == 0.0f, "past SND_VirtualizationTime (1 s) it is emulated: its voice is silent");
            system.setVolume(id, 0);
            for (int i = 0; i < 3; i++) frame(system);
            c.expect(gain() > 0.0f, "back above the threshold it takes its voices again");
            system.stop(id);
            for (int i = 0; i < 6; i++) frame(system);
        }
    }

    // The set flag 0x2000 (the ambience beds) keeps a set out of the emulation (0x5C8CC0)
    {
        std::pair<std::string, u32> flagged{"", 0};
        for (const auto& [name, key] : shippedSets(lib)) {
            const auto set = system.set(key);
            if (!set || set->playingLimitation != 0 || set->category != 0 || set->playMode > 1 ||
                !(set->flags & 0x2000))
                continue;
            if (firstFileSeconds(system, *set) < 4.0f) continue;
            flagged = {name, key};

            break;
        }

        c.expect(flagged.second != 0, "a long set with the flag 0x2000 is shipped: " + flagged.first);
        if (flagged.second) {
            system.worldReinit();
            for (int i = 0; i < 6; i++) frame(system);
            const auto id = system.play(flagged.second, u32(LyN::Sound::SlibType::Set));
            frame(system);
            frame(system);
            system.setVolume(id, -7500 - levelOf(system, id));
            for (int i = 0; i < 80; i++) frame(system);
            float gain = -1.0f;
            for (const auto& v : system.voices(id))
                if (!v.snapshot) gain = v.left + v.right;
            c.expect(gain > 0.0f,
                     "flagged 0x2000 it is never emulated: still heard after 80 updates under the threshold");
            system.stop(id);
            for (int i = 0; i < 6; i++) frame(system);
        }
    }

    // ---- SA-033: SLib's wall clock (0x5C1EC0 -> +0x1834, 0x462670) against the frame time (+0x182C) ----
    {
        const auto [name, key] = pickPlain(lib, system, 1.0f, 0);
        c.expect(key != 0, "a set for the start delay is shipped: " + name);
        if (key) {
            auto updatesToStart = [&](float wallDt) {
                LyN::Sound::PlayParams deferred;
                deferred.deferred = true;
                const auto id = system.play(key, u32(LyN::Sound::SlibType::Set), deferred);
                system.startDelaySet(id, 0.5f);
                int n = 0;
                while (n < 200 && system.voices(id).empty()) {
                    system.update(kFrame, wallDt);
                    n++;
                }

                system.stop(id);
                for (int i = 0; i < 6; i++) frame(system);
                return n;
            };

            const int steady = updatesToStart(-1.0f);
            const int slow = updatesToStart(0.1f);
            c.expect(steady >= 30 && steady <= 32,
                     "a start delay of 0.5 s at 60 updates a second starts after " + std::to_string(steady) +
                         " updates (the wall clock is the frame time when none is given)");
            c.expect(slow >= 5 && slow <= 7, "the same delay on frames of 0.1 s of wall clock starts after " +
                                                 std::to_string(slow) +
                                                 " updates: the delay is a wall-clock time, not a count of frames");
            system.update(kFrame, 0.25f);
            c.expect(system.frameTime() == kFrame && system.wallTime() == 0.25f,
                     "SLib's frame time (+0x182C) and its wall-clock time (+0x1834) are kept apart");
            system.update(kFrame);
            c.expect(system.wallTime() == kFrame,
                     "without a wall clock the engine's time is SLib's (the headless runs stay repeatable)");
        }
    }

    // ---- SA-020: an instance's playback clock (slib::ai vt+0x7C): the audio actually played, not the game's time ----
    {
        const auto [name, key] = pickPlain(lib, system, 3.0f, 0);
        if (key) {
            const auto id = system.play(key, u32(LyN::Sound::SlibType::Set));
            for (int i = 0; i < 30; i++) system.update(kFrame);  // updates alone play nothing
            const auto idle = system.playPosition(id);
            c.expect(idle && *idle == 0.0f, "the clock stands at 0 while no audio is pulled: " + name);
            for (int i = 0; i < 60; i++) {
                std::vector<float> pcm(system.outputRate() / 60 * 2);
                system.render(pcm.data(), u32(pcm.size() / 2));
            }

            const auto playing = system.playPosition(id);
            c.expect(playing && std::fabs(*playing - 1.0f) < 0.02f,
                     "one second of audio pulled: the clock reads 1.00 s (" +
                         std::to_string(playing ? *playing : -1.0f) + ")");
            system.pause(id);
            system.update(kFrame);
            for (int i = 0; i < 30; i++) {
                std::vector<float> pcm(system.outputRate() / 60 * 2);
                system.render(pcm.data(), u32(pcm.size() / 2));
            }

            const auto held = system.playPosition(id);
            c.expect(held && playing && *held == *playing, "a paused instance's clock holds where it is");
            system.setOutputPresent(false);
            c.expect(!system.playPosition(id), "with no audio device there is no clock to follow");
            system.setOutputPresent(true);
            system.stop(id);
            for (int i = 0; i < 6; i++) frame(system);
        }

        // [I] a voice that has played out and that SLib has not let go yet (its instance ends at the next update) reads the
        // wave's length, not 0: a sound track whose cue outlasts its sound (the swamp's Sondra cinematic: 3.84 s of sound, a
        // 3.85 s cue) must not be put back to its start by the frame between the end and the update
        const auto [shortName, shortKey] = pickPlain(lib, system, 0.5f, 0, 2.0f);
        c.expect(shortKey != 0, "a short set without limits is shipped: " + shortName);
        if (shortKey) {
            const auto id = system.play(shortKey, u32(LyN::Sound::SlibType::Set));
            frame(system);
            for (int i = 0; i < 60 * 3; i++) {  // the audio pulled for longer than the sound, no update in between
                std::vector<float> pcm(system.outputRate() / 60 * 2);
                system.render(pcm.data(), u32(pcm.size() / 2));
            }

            const auto played = system.playPosition(id);
            c.expect(played && *played > 0.4f,
                     "a played-out voice reads the wave's length before the instance is let go: " + shortName + " " +
                         std::to_string(played ? *played : -1.0f) + " s");
            system.update(kFrame);
            c.expect(!system.playing(id) && !system.playPosition(id),
                     "and nothing once the update has let the instance go");
        }

        const u32 mix = keyOf(lib, "SMX_CINE.smx");
        if (mix) {
            const auto id = system.play(mix, u32(LyN::Sound::SlibType::SceneMix));
            c.expect(id != 0 && !system.playPosition(id),
                     "a scene mix has no clock (0x404A30): the tracks that play one run by dt");
            system.stop(id);
            for (int i = 0; i < 400; i++) frame(system);
        }
    }

    std::printf("%d failures\n", c.failures);
    return c.failures ? 1 : 0;
}
