#include "Tools/Sound/SoundMixerChecks.h"


#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include <array>
#include <bit>

#include "Sound/SLib/Mixer/Positioning.h"
#include "Sound/SLib/Mixer/Volume.h"

// SoundMixerChecks (source): see the parts below.
// Folded together in wave 6b from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   sound_mixer_check.cpp         (no class of its own)

// Every scenario plays real snapshots and sets through snd::System, one update at a time, and compares what the mixer
// holds with the number the exe's code gives (the address in the line). Each scenario names the gap it closes
// (docs/sound_audit/gaps.md); without the change its line fails.
namespace {

constexpr float kFrame = 1.0f / 60.0f;

struct Check {
    int failures = 0;
    void expect(bool ok, const std::string& what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what.c_str());
        if (!ok) failures++;
    }
};

u32 keyOf(const LyN::BigFile::Library& lib, const std::string& name) {
    for (const auto& archive : lib.archives())
        for (const LyN::BigFile::Entry& e : archive->entries())
            if (e.name == name) return e.key;
    return 0;
}

void frames(LyN::Sound::System& system, int count) {
    for (int i = 0; i < count; i++) system.update(kFrame);
}

LyN::Sound::Millibel levelOf(const LyN::Sound::System& system, LyN::Sound::System::InstanceId id) {
    for (const auto& v : system.voices(id))
        if (!v.snapshot) return v.level;
    return LyN::Sound::kSilence - 1;  // no voice
}

LyN::Sound::Millibel groupLevel(const LyN::Sound::SceneMix& mix, u32 group) {
    const LyN::Sound::SceneMix::Group* g = mix.find(group);
    return g ? g->level : 0;
}

}  // namespace

int scanMixTags(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    std::vector<std::pair<std::string, u32>> mixes;
    for (const auto& archive : lib.archives())
        for (const LyN::BigFile::Entry& e : archive->entries())
            if (e.name.size() > 4 && e.name.substr(e.name.size() - 4) == ".smx") mixes.push_back({e.name, e.key});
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
        for (size_t i = 0; i < mix->excludedKeys.size(); i++) std::printf("%s%08X", i ? "," : "", mix->excludedKeys[i]);
        std::printf("] files=[");
        for (size_t i = 0; i < mix->mixFileLevels.size(); i++)
            std::printf("%s%08X:%d", i ? "," : "", mix->mixFileLevels[i].key, mix->mixFileLevels[i].level);
        std::printf("] overriding=%u ducking=%u", mix->overriding, mix->autoDucking);
        const auto& pv = mix->paramVolume;
        if (pv.present)
            std::printf(" paramVolume=%u,%u,%u,%.6g,%.6g,%.6g,%08X", pv.mode, pv.mute, pv.source, pv.smooth, pv.target,
                        pv.rate, pv.curveKey);
        std::printf(" groups=%zu\n",
                    std::count_if(mix->groups.begin(), mix->groups.end(), [](const auto& g) { return g.defined; }));
    }

    return 0;
}

int selfTestMixer(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    Check c;
    const u32 setType = u32(LyN::Sound::SlibType::Set);
    const u32 mixType = u32(LyN::Sound::SlibType::SceneMix);

    // ---- SA-005: the aux slot's effect class (0x5DDF90, 0x5DE620, 0x5DE520, 0x5DE5A0) ----
    // The project mix gives every slot class 3, no effect (0x5F7840; its aux voice has no platform effect, 0x5D8E70,
    // and is muted, 0x5D86A0). A room's reverb replaces it by a fade out, a swap and a fade in, and the reverb is
    // replaced by it again when no snapshot offers one: the tail does not stay for ever.
    {
        const auto& project = system.sceneMix();
        c.expect(project.complete && project.reverb[0].defined && project.reverb[0].type == 3 &&
                     project.reverb[1].defined && project.reverb[1].type == 3,
                 "SA-005 the project mix parses to its end and gives slots 0 and 1 the no-effect class 3");
        frames(system, 3);
        c.expect(system.reverbPreset().type == 3 && system.echoPreset().type == 3,
                 "SA-005 before any snapshot both slots hold the no-effect class");
        const u32 room = keyOf(lib, "SafeHouse_Room_Living.smx");
        const auto id = system.play(room, mixType);
        int arrival = -1;

        for (int i = 1; i <= 1200 && arrival < 0; i++) {
            system.update(kFrame);
            if (system.reverbPreset().type == 1) arrival = i;
        }

        c.expect(arrival > 3,
                 "SA-005 the room reverb replaces the no-effect class only after its fade out and the swap (frame " +
                     std::to_string(arrival) + ")");
        frames(system, 300);
        c.expect(system.reverbPreset().type == 1,
                 "SA-005 while the room's snapshot lives its reverb is the slot's effect");
        system.stop(id);
        int departure = -1;
        for (int i = 1; i <= 3000 && departure < 0; i++) {
            system.update(kFrame);
            if (system.reverbPreset().type == 3) departure = i;
        }

        c.expect(departure > 0,
                 "SA-005 the reverb goes when the room's snapshot ends: back to the no-effect class (frame " +
                     std::to_string(departure) + ")");
        const u32 street = keyOf(lib, "Ext_Street_Large_REV_ECH.smx");
        const auto outdoor = system.play(street, mixType);
        frames(system, 600);
        c.expect(system.echoPreset().type == 0, "SA-005 an outdoor mix brings its echo on slot 1");
        system.stop(outdoor);
        frames(system, 3000);
        c.expect(system.echoPreset().type == 3, "SA-005 and the echo goes with it");
    }

    // ---- SA-002: the exclusive-ducking cap (0x5D68F0) ----
    {
        const u32 gun = keyOf(lib, "SMX_Gun_Automatic.smx");
        const auto mix = system.sceneMixResource(gun);
        u32 bus = 0;

        if (mix)
            for (const auto& g : mix->groups)
                if (g.defined && g.level == -400) bus = g.id;
        c.expect(mix && mix->autoDucking && mix->complete && bus,
                 "SA-002 SMX_Gun_Automatic parses with the flag and its -400 mB bus");
        LyN::Sound::PlayParams half;
        half.volume = LyN::Sound::linearToMb(0.6f);
        const auto a = system.play(gun, mixType, half);
        frames(system, 3);
        const LyN::Sound::Millibel one = system.busOffset(bus);
        const auto b = system.play(gun, mixType, half);
        frames(system, 3);
        const LyN::Sound::Millibel two = system.busOffset(bus);
        const LyN::Sound::Millibel w1 =
            LyN::Sound::clampMb(LyN::Sound::roundAway(-400.0f * LyN::Sound::mbToLinear(LyN::Sound::linearToMb(0.6f))));
        c.expect(one == w1, "SA-002 one instance at weight 0.6 ducks the bus by " + std::to_string(w1) + " mB (" +
                                std::to_string(one) + ")");
        c.expect(two == -400,
                 "SA-002 a second at 0.6 adds only what is left of 1: the bus holds -400 mB, not the stacked sum (" +
                     std::to_string(two) + ")");
        system.destroy(a);
        system.destroy(b);
        frames(system, 3);

        // A mix without the flag stacks (the control)
        const u32 beat = keyOf(lib, "Smx_NoMoreLife_HeartBeat.smx");
        const auto beatMix = system.sceneMixResource(beat);
        const auto x = system.play(beat, mixType);

        frames(system, 3);
        const auto y = system.play(beat, mixType);
        frames(system, 3);
        c.expect(beatMix && !beatMix->autoDucking && system.busOffset(12) == 2 * groupLevel(*beatMix, 12),
                 "SA-002 a mix without the flag still stacks: two heartbeats duck the music bus by twice its level (" +
                     std::to_string(system.busOffset(12)) + ")");
        system.destroy(x);
        system.destroy(y);
        frames(system, 3);
    }

    // ---- SA-004: per-file levels (0x5E04B0, 0x5E0190) ----
    {
        const u32 mixKey = keyOf(lib, "Animals_ShutUp_6s.smx");
        const auto listMix = system.sceneMixResource(mixKey);

        // the first of the snapshot's files that sounds at once (some start after a delay)
        u32 listed = 0;
        if (listMix) {
            for (const auto& file : listMix->mixFileLevels) {
                if (listed) break;
                const auto probe = system.play(file.key, setType);
                frames(system, 3);
                if (probe && levelOf(system, probe) > LyN::Sound::kSilence) listed = file.key;
                if (probe) system.destroy(probe);
                frames(system, 2);
            }
        }

        const u32 other = keyOf(lib, "Amb_SafeHouse_Room_Hall.set");
        const auto listedId = system.play(listed, setType);
        const auto otherId = system.play(other, setType);

        frames(system, 3);
        const LyN::Sound::Millibel listedBefore = levelOf(system, listedId), otherBefore = levelOf(system, otherId);
        const auto mixId = system.play(mixKey, mixType);
        frames(system, 3);
        c.expect(listedBefore > LyN::Sound::kSilence && levelOf(system, listedId) == LyN::Sound::kSilence,
                 "SA-004 a set in a snapshot's per-file list takes its -10000 mB (" + std::to_string(listedBefore) +
                     " -> " + std::to_string(levelOf(system, listedId)) + ")");
        c.expect(levelOf(system, otherId) == otherBefore, "SA-004 a set not in the list is left alone");
        system.destroy(mixId);
        frames(system, 3);
        c.expect(levelOf(system, listedId) == listedBefore, "SA-004 and gets its level back when the snapshot is gone");
        system.destroy(listedId);
        system.destroy(otherId);
        frames(system, 3);

        // overriding (tag 18): the level moves toward the file's by the weight
        const u32 needle = keyOf(lib, "CINE_08_Doc_Needle_VI_01.smx");
        const u32 speaker = keyOf(lib, "Sfx_Speaker_Doc_Bunker_On.set");
        const auto sp = system.play(speaker, setType);

        frames(system, 3);
        const LyN::Sound::Millibel base = levelOf(system, sp);
        LyN::Sound::PlayParams halfWeight;
        halfWeight.volume = LyN::Sound::linearToMb(0.5f);
        const auto needleId = system.play(needle, mixType, halfWeight);
        frames(system, 24);  // into its 0.5 s fade in; the weight is read below
        const f32 w = system.voices(needleId).empty() ? 0.0f : system.voices(needleId).front().weight;

        // the snapshot also ducks buses (15, 29, 33) by its weight: the set's bus level is what the record moves
        const u32 bus = system.set(speaker)->group;
        const LyN::Sound::Millibel busNow = system.busLevel(bus);
        const LyN::Sound::Millibel expected =
            LyN::Sound::clampMb(LyN::Sound::roundAway((-10000.0f - f32(busNow)) * w + f32(busNow)));

        c.expect(base > LyN::Sound::kSilence && w > 0 && system.setBusLevel(bus, speaker) == expected,
                 "SA-004 an overriding snapshot moves the set's bus level toward its file's by the weight: bus " +
                     std::to_string(busNow) + " -> " + std::to_string(system.setBusLevel(bus, speaker)) +
                     " at weight " + std::to_string(w) + " (" + std::to_string(expected) + ")");
        system.destroy(needleId);
        system.destroy(sp);
        frames(system, 3);
    }

    // ---- SA-004: excluded files (0x5E0130, 0x5DF210): the registered snapshot's bus levels skip the sets it names ----
    {
        const u32 focus = keyOf(lib, "Focus_Chill.smx");
        const u32 gate = keyOf(lib, "GPE_Doors_WallGate_Open.set");
        const auto gateSet = system.set(gate);

        // a set on the same bus that the list does not name
        u32 control = 0;
        for (const auto& archive : lib.archives()) {
            for (const LyN::BigFile::Entry& e : archive->entries()) {
                if (control || e.name.size() < 4 || e.name.substr(e.name.size() - 4) != ".set") continue;
                const auto s = system.set(e.key);
                bool timed = false;
                if (s)
                    for (const LyN::Sound::Insert& in : s->inserts)
                        timed |= in.isUser() || in.type == LyN::Sound::Insert::kFadeIn ||
                                 in.type == LyN::Sound::Insert::kFadeOut;
                if (s && gateSet && s->group == gateSet->group && e.key != gate && s->playMode == 0 &&
                    !s->files.empty() && s->fileTypes[0] == u32(LyN::Sound::SlibType::Wave) &&
                    !s->insert(LyN::Sound::Insert::kVolume3d) && !timed && s->fileDescs[0].delay == 0)
                    control = e.key;
            }
        }

        const auto gateId = system.play(gate, setType);
        const auto controlId = control ? system.play(control, setType) : 0;
        frames(system, 3);
        const LyN::Sound::Millibel gateBefore = levelOf(system, gateId), controlBefore = levelOf(system, controlId);
        const auto focusId = system.play(focus, mixType);
        frames(system, 3);
        c.expect(control && gateBefore > LyN::Sound::kSilence && controlBefore > LyN::Sound::kSilence,
                 "SA-004 a set with no inserts shares the excluded set's bus");
        c.expect(levelOf(system, gateId) == gateBefore,
                 "SA-004 the excluded set does not hear the snapshot's -1208 mB on its bus (" +
                     std::to_string(gateBefore) + " -> " + std::to_string(levelOf(system, gateId)) + ")");
        c.expect(levelOf(system, controlId) == controlBefore - 1208,
                 "SA-004 another set on that bus does (" + std::to_string(controlBefore) + " -> " +
                     std::to_string(levelOf(system, controlId)) + ")");
        system.destroy(focusId);
        system.destroy(gateId);
        if (controlId) system.destroy(controlId);
        frames(system, 3);
    }

    // ---- SA-003: tag 19, the volume from a curve of a game value (0x5EF6D0) ----
    {
        const u32 rain = keyOf(lib, "SMX_HeavyRain_No3DVol.smx");
        const auto mix = system.sceneMixResource(rain);
        const bool parsed = mix && mix->complete && mix->paramVolume.present && mix->paramVolume.source == 0x16;

        c.expect(parsed, "SA-003 the heavy rain's mix parses through tag 19 to its end, reading global parameter 5");
        if (parsed) {
            const auto curve = system.curve(mix->paramVolume.curveKey);
            u32 bus = 0;
            for (const auto& g : mix->groups)
                if (g.defined && g.level == 417) bus = g.id;
            const f32 xs[2] = {curve->minX, curve->maxX};
            LyN::Sound::Millibel offsets[2] = {};
            LyN::Sound::Millibel expected[2] = {};

            for (int i = 0; i < 2; i++) {
                system.setGameParam(5, xs[i]);
                const auto id = system.play(rain, mixType);
                frames(system, 3);
                offsets[i] = system.busOffset(bus);
                const LyN::Sound::Millibel y = LyN::Sound::roundAway(curve->evaluate(xs[i]) * 100.0f);
                expected[i] =
                    LyN::Sound::clampMb(LyN::Sound::roundAway(417.0f * LyN::Sound::mbToLinear(LyN::Sound::clampMb(y))));
                system.destroy(id);
                frames(system, 3);
            }

            c.expect(bus && offsets[0] == expected[0] && offsets[1] == expected[1] && offsets[0] != offsets[1],
                     "SA-003 the snapshot's bus follows the curve of global 5: " + std::to_string(offsets[0]) +
                         " mB at x " + std::to_string(xs[0]) + ", " + std::to_string(offsets[1]) + " mB at x " +
                         std::to_string(xs[1]));
            system.setGameParam(5, 0.0f);
        }

        const char* lost[] = {"Amb_Sfx_RainObject_Smx.smx", "Music_MusicOff_MusicRadioVolumeDrecrease.smx"};
        for (const char* name : lost) {
            const auto m = system.sceneMixResource(keyOf(lib, name));
            c.expect(m && m->complete && m->autoDucking,
                     std::string("SA-003 ") + name + " reaches its exclusive-ducking tag");
        }
    }

    // ---- SA-007: the 3D volume insert's per-axis curves (0x5F3830) ----
    {
        std::string found;
        u32 setKey = 0;
        for (const auto& archive : lib.archives()) {
            for (const LyN::BigFile::Entry& e : archive->entries()) {
                if (setKey || e.name.rfind("Zmb_Gen_Sfx_BodyFall_", 0) != 0 || e.name.size() < 4 ||
                    e.name.substr(e.name.size() - 4) != ".set")
                    continue;
                const auto s = system.set(e.key);
                const LyN::Sound::Insert* v3 = s ? s->insert(LyN::Sound::Insert::kVolume3d) : nullptr;
                if (v3 && v3->volume3d.curves[0]) {
                    setKey = e.key;
                    found = e.name;
                }
            }
        }

        c.expect(setKey != 0, "SA-007 a zombie body-fall set names a curve for its 3D volume (" + found + ")");
        if (setKey) {
            const auto set = system.set(setKey);
            const LyN::Sound::Volume3d& v = set->insert(LyN::Sound::Insert::kVolume3d)->volume3d;
            const auto curve = system.curve(v.curves[0]);
            LyN::Sound::Millibel measured[3] = {};
            const f32 distances[3] = {2.0f, 9.0f, 26.0f};

            // one instance moved along the x axis: its random volume stays, and so do all but the distance's terms
            LyN::Sound::PlayParams p;
            p.positioned = true;
            p.position = {distances[0], 0, 0};
            const auto id = system.play(setKey, setType, p);
            for (int i = 0; i < 3; i++) {
                system.setPosition(id, {distances[i], 0, 0});
                frames(system, 3);

                // the level without the user inserts' (some of these sets also read the distance, source 0x33)
                const auto voices = system.voices(id);
                measured[i] = voices.empty() ? 0 : voices.front().level - voices.front().userVolume;
            }

            system.destroy(id);
            frames(system, 2);
            auto atDistance = [&](f32 d) {
                return LyN::Sound::roundAway(curve->evaluate(std::min(std::max(d, curve->minX), curve->maxX)) * 100.0f);
            };

            const bool shape = measured[0] - measured[1] == atDistance(2.0f) - atDistance(9.0f) &&
                               measured[1] - measured[2] == atDistance(9.0f) - atDistance(26.0f);
            const bool differs = atDistance(2.0f) - atDistance(26.0f) !=
                                 LyN::Sound::attenuationAxis(v, 0, 2.0f) - LyN::Sound::attenuationAxis(v, 0, 26.0f);

            c.expect(shape && differs,
                     "SA-007 the level follows the authored curve with distance, not the near/mid/far law: " +
                         std::to_string(measured[0]) + " / " + std::to_string(measured[1]) + " / " +
                         std::to_string(measured[2]) + " mB at 2 / 9 / 26 m; the curve " +
                         std::to_string(atDistance(2.0f)) + " / " + std::to_string(atDistance(9.0f)) + " / " +
                         std::to_string(atDistance(26.0f)));
        }
    }

    // ---- SA-022: the snapshot's stop timer only asks (0x5D5560), SLib runs the stop at the next update (0x5D5500) ----
    {
        const u32 shot = keyOf(lib, "SMX_Gun_Shoot.smx");
        const auto mix = system.sceneMixResource(shot);
        const auto id = system.play(shot, mixType);
        f32 timer = mix ? mix->time : 0.0f;
        int expiry = 0;

        for (int i = 1; i <= 200 && !expiry; i++) {
            timer -= kFrame;
            if (timer <= 0) expiry = i;
        }

        std::vector<f32> weights;
        for (int i = 1; i <= expiry + 3; i++) {
            system.update(kFrame);
            const auto v = system.voices(id);
            weights.push_back(v.empty() ? 0.0f : v.front().weight);
        }

        // the timer runs out on update `expiry`; the stop (the fade out's first step) is the next update's
        c.expect(expiry > 0 && weights[expiry - 1] == 1.0f && weights[expiry] == 1.0f && weights[expiry + 1] < 1.0f,
                 "SA-022 the timer that runs out on update " + std::to_string(expiry) +
                     " starts the fade out on the next: weights " + std::to_string(weights[expiry - 1]) + " " +
                     std::to_string(weights[expiry]) + " " + std::to_string(weights[expiry + 1]));
        system.destroy(id);
        frames(system, 3);
    }

    // ---- SA-006: group inserts 0 (the pan insert's bounds) and 2 (the 3D volume insert's distances), 0x5E0430 ----
    {
        // type 0 at the function the engine calls (0x5F26E0): a scale of 0 centres a source off to the side
        LyN::Sound::Insert::Pan pan;
        pan.bounds[0] = {2.0f, -1.0f, 1.0f, 0.0f};
        pan.bounds[1] = {2.0f, -1.0f, 1.0f, 0.0f};
        pan.channelFlags[0] = 0x10000u;
        const LyN::Sound::PanThresholds thresholds;
        const Gear::Vec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};
        const auto plain = LyN::Sound::positionedPan(pan, 0x10000u, {1, -5, 0}, {0, 0, 0}, {0, 1, 0}, {0, 0, 1},
                                                     thresholds, nullptr, axes);
        LyN::Sound::PanBoundsOverride centre;

        centre.values = {0, 0, -1, -1, 1, 1};
        centre.weight = 1.0f;
        const auto centred = LyN::Sound::positionedPan(pan, 0x10000u, {1, -5, 0}, {0, 0, 0}, {0, 1, 0}, {0, 0, 1},
                                                       thresholds, nullptr, axes, &centre);
        c.expect(plain[0].left != plain[0].right && std::fabs(centred[0].left - centred[0].right) < 1e-6f,
                 "SA-006 a type-0 group insert with scale 0 centres a positioned source (" +
                     std::to_string(plain[0].left) + "/" + std::to_string(plain[0].right) + " -> " +
                     std::to_string(centred[0].left) + "/" + std::to_string(centred[0].right) + ")");
        const auto labyrinth = system.sceneMixResource(keyOf(lib, "Tower_WaterLabyrinth.smx"));
        u32 bus = 0;
        std::array<f32, 6> words{};

        if (labyrinth)
            for (const auto& g : labyrinth->groups)
                for (const auto& in : g.inserts)
                    if (g.defined && in.type == 2 && in.data.size() == 4) {
                        bus = g.id;
                        for (size_t i = 0; i < 4; i++) words[i] = std::bit_cast<f32>(in.data[i]);
                    }

        // a positioned set on that bus (or below it) whose 3D volume has no curve
        u32 setKey = 0;
        for (const auto& archive : lib.archives()) {
            for (const LyN::BigFile::Entry& e : archive->entries()) {
                if (setKey || e.name.size() < 4 || e.name.substr(e.name.size() - 4) != ".set") continue;
                const auto s = system.set(e.key);
                const LyN::Sound::Insert* v3 = s ? s->insert(LyN::Sound::Insert::kVolume3d) : nullptr;
                bool audible = false;  // loud enough between mid and far to see a change

                if (s && v3 && s->playMode == 0 && !s->files.empty()) {
                    LyN::Sound::PlayParams probe;
                    probe.positioned = true;
                    probe.position = {
                        v3->volume3d.range[0][1] + 0.1f * (v3->volume3d.range[0][2] - v3->volume3d.range[0][1]), 0, 0};
                    const auto pid = system.play(e.key, setType, probe);
                    frames(system, 3);
                    audible = pid && levelOf(system, pid) > -4000;
                    if (pid) system.destroy(pid);
                    frames(system, 2);
                }

                if (audible && v3 && (v3->volume3d.flags & 1) && !v3->volume3d.curves[0] &&
                    (s->group == bus || s->group == 16 || s->group == 17) && s->playMode == 0 && !s->files.empty() &&
                    s->fileDescs[0].delay == 0 && v3->volume3d.range[0][2] > v3->volume3d.range[0][1] + 5)
                    setKey = e.key;
            }
        }

        c.expect(bus == 15 && setKey != 0,
                 "SA-006 Tower_WaterLabyrinth has its type-2 insert on bus 15, and a 3D set plays below it");
        if (bus && setKey) {
            const auto set = system.set(setKey);
            const LyN::Sound::Volume3d& v = set->insert(LyN::Sound::Insert::kVolume3d)->volume3d;
            LyN::Sound::PlayParams p;

            p.positioned = true;
            const f32 d = v.range[0][1] + 0.1f * (v.range[0][2] - v.range[0][1]);  // between mid and far
            p.position = {d, 0, 0};
            const auto id = system.play(setKey, setType, p);
            frames(system, 3);
            const LyN::Sound::Millibel before = levelOf(system, id);
            const LyN::Sound::Millibel busBefore = system.busLevel(set->group);
            const auto mixId = system.play(keyOf(lib, "Tower_WaterLabyrinth.smx"), mixType);

            frames(system, 3);
            const f32 w = system.voices(mixId).empty() ? 0.0f : system.voices(mixId).front().weight;
            LyN::Sound::Volume3dScale scale{words[0], words[1], words[2], words[3], w};
            const LyN::Sound::Millibel delta =
                LyN::Sound::attenuationAxis(v, 0, d, 1.0f, nullptr, &scale) - LyN::Sound::attenuationAxis(v, 0, d);
            const LyN::Sound::Millibel busDelta = system.busLevel(set->group) - busBefore;

            c.expect(w > 0.99f && delta != 0 && levelOf(system, id) - before == delta + busDelta,
                     "SA-006 a type-2 group insert stretches the 3D law of a set on its bus: " +
                         std::to_string(before) + " -> " + std::to_string(levelOf(system, id)) + " mB (" +
                         std::to_string(delta) + " from the law, " + std::to_string(busDelta) + " from the bus)");
            system.destroy(mixId);
            system.destroy(id);
            frames(system, 3);
        }
    }

    // ---- SA-009: the Doppler insert (0x5F44E0) ----
    {
        const u32 heli = keyOf(lib, "GPE_Helicopter_Lp.set");
        const auto set = system.set(heli);
        const LyN::Sound::Insert* dop = set ? set->insert(LyN::Sound::Insert::kDoppler) : nullptr;

        c.expect(dop != nullptr, "SA-009 the helicopter loop carries a Doppler insert");
        if (dop) {
            LyN::Sound::PlayParams p;
            p.positioned = true;
            p.position = {100, 0, 0};
            const auto id = system.play(heli, setType, p);
            frames(system, 4);
            const f32 rest = system.voices(id).front().pitch;
            f32 x = 100;
            for (int i = 0; i < 5; i++) {  // 2 m a frame toward the listener: 120 m/s
                x -= 2.0f;
                system.setPosition(id, {x, 0, 0});
                system.update(kFrame);
            }

            const f32 moving = system.voices(id).front().pitch;
            const f32 length = x;
            const f32 along = 120.0f * length;  // (micro velocity - source velocity) . (source - micro)
            f32 factor;

            if (dop->dopplerCurve) {
                factor = system.curve(dop->dopplerCurve)->evaluate(along / length);
            } else {
                factor = dop->dopplerFactor * (along / (length * 300.0f)) + 1.0f;
                factor = std::min(std::max(factor, dop->dopplerMin), dop->dopplerMax);
            }

            c.expect(std::fabs(moving / rest - factor) < 2e-3f && factor != 1.0f,
                     "SA-009 a helicopter closing at 120 m/s is heard at the Doppler pitch: x" +
                         std::to_string(moving / rest) + " (the insert: x" + std::to_string(factor) + ")");
            system.destroy(id);
            frames(system, 3);
        }
    }

    // ---- SA-009: the cone insert (0x5F5890, 0x5F5AD0) ----
    {
        u32 coneSet = 0;
        for (const char* name :
             {"Amb_Sfx_Neon_Buzz_Lp_01.set", "Amb_Sfx_Neon_Buzz_Lp_02.set", "Amb_Sfx_WaterStream_Sink.set"}) {
            const auto s = system.set(keyOf(lib, name));
            if (!coneSet && s && s->insert(LyN::Sound::Insert::kCone)) coneSet = keyOf(lib, name);
        }

        c.expect(coneSet != 0, "SA-009 a neon buzz carries a cone insert");
        if (coneSet) {
            const auto set = system.set(coneSet);
            const LyN::Sound::Insert& cone = *set->insert(LyN::Sound::Insert::kCone);
            const Gear::Vec3 o{cone.coneOrientation[0], cone.coneOrientation[1], cone.coneOrientation[2]};
            const Gear::Vec3 axis = o * (1.0f / Gear::length(o));
            LyN::Sound::PlayParams p;

            p.positioned = true;
            p.position = {0, 0, 0};
            const auto id = system.play(coneSet, setType, p);
            LyN::Sound::Listener ahead;
            ahead.position = axis * 1.5f;
            system.setListener(ahead);
            frames(system, 3);
            const auto front = system.voices(id).front();
            LyN::Sound::Listener behind;
            behind.position = axis * -1.5f;
            system.setListener(behind);
            frames(system, 3);
            const auto back = system.voices(id).front();
            const auto volume = cone.coneVolumeCurve ? system.curve(cone.coneVolumeCurve) : nullptr;
            const LyN::Sound::Millibel inside =
                volume ? LyN::Sound::roundAway(volume->evaluate(volume->minX) * 100.0f) : 0;
            const LyN::Sound::Millibel outside =
                volume ? LyN::Sound::roundAway(volume->evaluate(volume->maxX) * 100.0f) : -10000;

            c.expect(front.userVolume - back.userVolume == inside - outside && inside != outside,
                     "SA-009 the cone is " + std::to_string(inside) + " mB inside and " + std::to_string(outside) +
                         " mB behind its axis (measured " + std::to_string(front.userVolume) + " / " +
                         std::to_string(back.userVolume) + ")");
            system.setListener(LyN::Sound::Listener{});
            system.destroy(id);
            frames(system, 3);
        }
    }

    // ---- SA-008: user-insert targets 5..8 (the sends) and 3 (a pan coordinate), 0x5CB710 ----
    {
        const u32 choir = keyOf(lib, "Music_Radio_Choir_Rd.set");
        const auto set = system.set(choir);
        const LyN::Sound::Insert* send5 = nullptr;

        if (set)
            for (const LyN::Sound::Insert& in : set->inserts)
                if (in.isUser() && in.userTarget() == 5) send5 = &in;
        c.expect(send5 != nullptr, "SA-008 the choir radio has a user insert on aux send 0 (target 5)");
        if (send5) {
            const auto curve = system.curve(send5->curveKey);
            const auto id = system.play(choir, setType);
            frames(system, 2);
            const f32 early = system.voices(id).front().wetSend;

            // 5 s: the insert's clock starts at the curve's first x (0x5CC160 clamps it) and runs on
            const int count = 300;
            f32 t = 0;
            for (int i = 2; i < count; i++) {
                system.update(kFrame);
            }

            t = std::min(std::max(0.0f, curve->minX), curve->maxX);
            for (int i = 0; i < count; i++) t += kFrame;  // the insert's clock, as it accumulates it
            const f32 late = system.voices(id).front().wetSend;
            const LyN::Sound::Millibel y =
                LyN::Sound::roundAway(curve->evaluate(std::min(std::max(t, curve->minX), curve->maxX)) * 100.0f);

            c.expect(early > 0 && std::fabs(late / early - LyN::Sound::mbToLinear(LyN::Sound::clampMb(y))) <
                                      0.02f * (late / early + 1e-6f) + 1e-4f,
                     "SA-008 the send follows the insert's curve: x" + std::to_string(late / early) +
                         " after 5 s, the curve's " + std::to_string(y) + " mB is x" +
                         std::to_string(LyN::Sound::mbToLinear(LyN::Sound::clampMb(y))));
            system.destroy(id);
            frames(system, 3);
        }

        // target 3 on a set with no pan insert: a whisper at coordinate -1 is heard on the left only
        const u32 whisper = keyOf(lib, "Amb_Sfx_Whisper_Child1_Rd.set");
        const auto id = system.play(whisper, setType);
        LyN::Sound::System::VoiceInfo voice;
        bool got = false;

        for (int i = 0; i < 600 && !got; i++) {  // its first file starts after a delay of 3 s
            system.update(kFrame);
            const auto v = system.voices(id);
            if (!v.empty() && v.front().level > LyN::Sound::kSilence) {
                voice = v.front();
                got = true;
            }
        }

        c.expect(got && voice.left > 1e-3f && voice.right < voice.left * 1e-3f,
                 "SA-008 a user insert's pan coordinate -1 puts a set with no pan insert on the left speaker only (" +
                     std::to_string(voice.left) + " / " + std::to_string(voice.right) + ")");
        system.destroy(id);
        frames(system, 3);
    }

    std::printf(c.failures ? "mixer self-test FAILED\n" : "mixer self-test passed\n");
    return c.failures ? 1 : 0;
}
