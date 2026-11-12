#include "tools/sound_mixer_check.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "snd/slib/attenuation.h"
#include "snd/slib/volume.h"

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

u32 keyOf(const big::Library& lib, const std::string& name) {
    for (const auto& archive : lib.archives())
        for (const big::Entry& e : archive->entries())
            if (e.name == name) return e.key;
    return 0;
}

void frames(snd::System& system, int count) {
    for (int i = 0; i < count; i++) system.update(kFrame);
}

snd::Millibel levelOf(const snd::System& system, snd::System::InstanceId id) {
    for (const auto& v : system.voices(id))
        if (!v.snapshot) return v.level;
    return snd::kSilence - 1;  // no voice
}

snd::Millibel groupLevel(const snd::SceneMix& mix, u32 group) {
    const snd::SceneMix::Group* g = mix.find(group);
    return g ? g->level : 0;
}

}  // namespace

int scanMixTags(const big::Library& lib, snd::System& system) {
    std::vector<std::pair<std::string, u32>> mixes;
    for (const auto& archive : lib.archives())
        for (const big::Entry& e : archive->entries())
            if (e.name.size() > 4 && e.name.substr(e.name.size() - 4) == ".smx") mixes.push_back({e.name, e.key});
    std::sort(mixes.begin(), mixes.end());
    mixes.erase(std::unique(mixes.begin(), mixes.end()), mixes.end());
    for (const auto& [name, key] : mixes) {
        const auto mix = system.sceneMixResource(key);
        if (!mix) {
            std::printf("%s unreadable\n", name.c_str());
            continue;
        }
        std::printf("%s complete=%d version=%#x priority=%u time=%.6g", name.c_str(), mix->complete ? 1 : 0, mix->version,
                    mix->priority, mix->time);
        std::printf(" excluded=[");
        for (size_t i = 0; i < mix->excludedKeys.size(); i++) std::printf("%s%08X", i ? "," : "", mix->excludedKeys[i]);
        std::printf("] files=[");
        for (size_t i = 0; i < mix->mixFileLevels.size(); i++)
            std::printf("%s%08X:%d", i ? "," : "", mix->mixFileLevels[i].key, mix->mixFileLevels[i].level);
        std::printf("] overriding=%u ducking=%u", mix->overriding, mix->autoDucking);
        const auto& pv = mix->paramVolume;
        if (pv.present)
            std::printf(" paramVolume=%u,%u,%u,%.6g,%.6g,%.6g,%08X", pv.mode, pv.mute, pv.source, pv.smooth, pv.target, pv.rate,
                        pv.curveKey);
        std::printf(" groups=%zu\n", std::count_if(mix->groups.begin(), mix->groups.end(), [](const auto& g) { return g.defined; }));
    }
    return 0;
}

int selfTestMixer(const big::Library& lib, snd::System& system) {
    Check c;
    const u32 setType = u32(snd::SlibType::Set);
    const u32 mixType = u32(snd::SlibType::SceneMix);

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
        c.expect(system.zd_ReverbPreset().type == 3 && system.zd_EchoPreset().type == 3,
                 "SA-005 before any snapshot both slots hold the no-effect class");
        const u32 room = keyOf(lib, "SafeHouse_Room_Living.smx");
        const auto id = system.play(room, mixType);
        int arrival = -1;
        for (int i = 1; i <= 1200 && arrival < 0; i++) {
            system.update(kFrame);
            if (system.zd_ReverbPreset().type == 1) arrival = i;
        }
        c.expect(arrival > 3, "SA-005 the room reverb replaces the no-effect class only after its fade out and the swap (frame " +
                                  std::to_string(arrival) + ")");
        frames(system, 300);
        c.expect(system.zd_ReverbPreset().type == 1, "SA-005 while the room's snapshot lives its reverb is the slot's effect");
        system.stop(id);
        int departure = -1;
        for (int i = 1; i <= 3000 && departure < 0; i++) {
            system.update(kFrame);
            if (system.zd_ReverbPreset().type == 3) departure = i;
        }
        c.expect(departure > 0, "SA-005 the reverb goes when the room's snapshot ends: back to the no-effect class (frame " +
                                    std::to_string(departure) + ")");
        const u32 street = keyOf(lib, "Ext_Street_Large_REV_ECH.smx");
        const auto outdoor = system.play(street, mixType);
        frames(system, 600);
        c.expect(system.zd_EchoPreset().type == 0, "SA-005 an outdoor mix brings its echo on slot 1");
        system.stop(outdoor);
        frames(system, 3000);
        c.expect(system.zd_EchoPreset().type == 3, "SA-005 and the echo goes with it");
    }

    // ---- SA-002: the exclusive-ducking cap (0x5D68F0) ----
    {
        const u32 gun = keyOf(lib, "SMX_Gun_Automatic.smx");
        const auto mix = system.sceneMixResource(gun);
        u32 bus = 0;
        if (mix)
            for (const auto& g : mix->groups)
                if (g.defined && g.level == -400) bus = g.id;
        c.expect(mix && mix->autoDucking && mix->complete && bus, "SA-002 SMX_Gun_Automatic parses with the flag and its -400 mB bus");
        snd::PlayParams half;
        half.volume = snd::linearToMb(0.6f);
        const auto a = system.play(gun, mixType, half);
        frames(system, 3);
        const snd::Millibel one = system.busOffset(bus);
        const auto b = system.play(gun, mixType, half);
        frames(system, 3);
        const snd::Millibel two = system.busOffset(bus);
        const snd::Millibel w1 = snd::clampMb(snd::roundAway(-400.0f * snd::mbToLinear(snd::linearToMb(0.6f))));
        c.expect(one == w1, "SA-002 one instance at weight 0.6 ducks the bus by " + std::to_string(w1) + " mB (" +
                                std::to_string(one) + ")");
        c.expect(two == -400, "SA-002 a second at 0.6 adds only what is left of 1: the bus holds -400 mB, not the stacked sum (" +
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
                if (probe && levelOf(system, probe) > snd::kSilence) listed = file.key;
                if (probe) system.destroy(probe);
                frames(system, 2);
            }
        }
        const u32 other = keyOf(lib, "Amb_SafeHouse_Room_Hall.set");
        const auto listedId = system.play(listed, setType);
        const auto otherId = system.play(other, setType);
        frames(system, 3);
        const snd::Millibel listedBefore = levelOf(system, listedId), otherBefore = levelOf(system, otherId);
        const auto mixId = system.play(mixKey, mixType);
        frames(system, 3);
        c.expect(listedBefore > snd::kSilence && levelOf(system, listedId) == snd::kSilence,
                 "SA-004 a set in a snapshot's per-file list takes its -10000 mB (" + std::to_string(listedBefore) + " -> " +
                     std::to_string(levelOf(system, listedId)) + ")");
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
        const snd::Millibel base = levelOf(system, sp);
        snd::PlayParams halfWeight;
        halfWeight.volume = snd::linearToMb(0.5f);
        const auto needleId = system.play(needle, mixType, halfWeight);
        frames(system, 24);  // into its 0.5 s fade in; the weight is read below
        const f32 w = system.voices(needleId).empty() ? 0.0f : system.voices(needleId).front().weight;
        // the snapshot also ducks buses (15, 29, 33) by its weight: the set's bus level is what the record moves
        const u32 bus = system.set(speaker)->group;
        const snd::Millibel busNow = system.busLevel(bus);
        const snd::Millibel expected = snd::clampMb(snd::roundAway((-10000.0f - f32(busNow)) * w + f32(busNow)));
        c.expect(base > snd::kSilence && w > 0 && system.setBusLevel(bus, speaker) == expected,
                 "SA-004 an overriding snapshot moves the set's bus level toward its file's by the weight: bus " +
                     std::to_string(busNow) + " -> " + std::to_string(system.setBusLevel(bus, speaker)) + " at weight " +
                     std::to_string(w) + " (" + std::to_string(expected) + ")");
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
            for (const big::Entry& e : archive->entries()) {
                if (control || e.name.size() < 4 || e.name.substr(e.name.size() - 4) != ".set") continue;
                const auto s = system.set(e.key);
                bool timed = false;
                if (s)
                    for (const snd::Insert& in : s->inserts)
                        timed |= in.isUser() || in.type == snd::Insert::kFadeIn || in.type == snd::Insert::kFadeOut;
                if (s && gateSet && s->group == gateSet->group && e.key != gate && s->playMode == 0 && !s->files.empty() &&
                    s->fileTypes[0] == u32(snd::SlibType::Wave) && !s->insert(snd::Insert::kVolume3d) && !timed &&
                    s->fileDescs[0].delay == 0)
                    control = e.key;
            }
        }
        const auto gateId = system.play(gate, setType);
        const auto controlId = control ? system.play(control, setType) : 0;
        frames(system, 3);
        const snd::Millibel gateBefore = levelOf(system, gateId), controlBefore = levelOf(system, controlId);
        const auto focusId = system.play(focus, mixType);
        frames(system, 3);
        c.expect(control && gateBefore > snd::kSilence && controlBefore > snd::kSilence,
                 "SA-004 a set with no inserts shares the excluded set's bus");
        c.expect(levelOf(system, gateId) == gateBefore,
                 "SA-004 the excluded set does not hear the snapshot's -1208 mB on its bus (" + std::to_string(gateBefore) +
                     " -> " + std::to_string(levelOf(system, gateId)) + ")");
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
            snd::Millibel offsets[2] = {};
            snd::Millibel expected[2] = {};
            for (int i = 0; i < 2; i++) {
                system.setGameParam(5, xs[i]);
                const auto id = system.play(rain, mixType);
                frames(system, 3);
                offsets[i] = system.busOffset(bus);
                const snd::Millibel y = snd::roundAway(curve->evaluate(xs[i]) * 100.0f);
                expected[i] = snd::clampMb(snd::roundAway(417.0f * snd::mbToLinear(snd::clampMb(y))));
                system.destroy(id);
                frames(system, 3);
            }
            c.expect(bus && offsets[0] == expected[0] && offsets[1] == expected[1] && offsets[0] != offsets[1],
                     "SA-003 the snapshot's bus follows the curve of global 5: " + std::to_string(offsets[0]) + " mB at x " +
                         std::to_string(xs[0]) + ", " + std::to_string(offsets[1]) + " mB at x " + std::to_string(xs[1]));
            system.setGameParam(5, 0.0f);
        }
        const char* lost[] = {"Amb_Sfx_RainObject_Smx.smx", "Music_MusicOff_MusicRadioVolumeDrecrease.smx"};
        for (const char* name : lost) {
            const auto m = system.sceneMixResource(keyOf(lib, name));
            c.expect(m && m->complete && m->autoDucking, std::string("SA-003 ") + name + " reaches its exclusive-ducking tag");
        }
    }

    // ---- SA-007: the 3D volume insert's per-axis curves (0x5F3830) ----
    {
        std::string found;
        u32 setKey = 0;
        for (const auto& archive : lib.archives()) {
            for (const big::Entry& e : archive->entries()) {
                if (setKey || e.name.rfind("Zmb_Gen_Sfx_BodyFall_", 0) != 0 || e.name.size() < 4 ||
                    e.name.substr(e.name.size() - 4) != ".set")
                    continue;
                const auto s = system.set(e.key);
                const snd::Insert* v3 = s ? s->insert(snd::Insert::kVolume3d) : nullptr;
                if (v3 && v3->volume3d.curves[0]) {
                    setKey = e.key;
                    found = e.name;
                }
            }
        }
        c.expect(setKey != 0, "SA-007 a zombie body-fall set names a curve for its 3D volume (" + found + ")");
        if (setKey) {
            const auto set = system.set(setKey);
            const snd::Volume3d& v = set->insert(snd::Insert::kVolume3d)->volume3d;
            const auto curve = system.curve(v.curves[0]);
            snd::Millibel measured[3] = {};
            const f32 distances[3] = {2.0f, 9.0f, 26.0f};
            // one instance moved along the x axis: its random volume stays, and so do all but the distance's terms
            snd::PlayParams p;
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
                return snd::roundAway(curve->evaluate(std::min(std::max(d, curve->minX), curve->maxX)) * 100.0f);
            };
            const bool shape = measured[0] - measured[1] == atDistance(2.0f) - atDistance(9.0f) &&
                               measured[1] - measured[2] == atDistance(9.0f) - atDistance(26.0f);
            const bool differs = atDistance(2.0f) - atDistance(26.0f) !=
                                 snd::attenuationAxis(v, 0, 2.0f) - snd::attenuationAxis(v, 0, 26.0f);
            c.expect(shape && differs, "SA-007 the level follows the authored curve with distance, not the near/mid/far law: " +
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

    std::printf(c.failures ? "mixer self-test FAILED\n" : "mixer self-test passed\n");
    return c.failures ? 1 : 0;
}
