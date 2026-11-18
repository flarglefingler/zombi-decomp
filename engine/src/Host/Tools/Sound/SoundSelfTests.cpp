#include "Tools/Sound/SoundCommon.h"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>
#include "Gear/Logging/Fatal.h"
#include "Gear/Logging/Log.h"
#include "K3D/Scene.h"
#include "Sound/SLib/Resources/ChainSource.h"
#include "Sound/SLib/Mixer/AuxBus.h"
#include "Sound/SnkKit.h"
#include "Sound/SLib/Resources/Set.h"
#include "Sound/SoundWorld.h"
#include "Sound/SLib/System/PropagationWorld.h"
#include "Tools/Sound/SoundMixerChecks.h"
#include "Tools/Sound/SoundVoiceChecks.h"
#include "Sound/SnlModifier.h"
#include "World/WorldGroup.h"
#include "Math/Trmatrix.h"
#include "Zones/Zone.h"
#include "Gear/Logging/DebugSwitches.h"

namespace Host::Tools {

namespace {

// --selftest-chain: the chain's queue (Sound/SLib/Resources/ChainSource.h) hands its segments over without a gap, in
// one read or in many, a silence between two files included, and ends once it is sealed and drained
class RampSource final : public LyN::Sound::Source {
public:
    RampSource(i16 from, u32 length) : next_(from), left_(length) {}
    u32 channels() const override { return 1; }
    u32 sampleRate() const override { return 32000; }
    bool ready() const override { return true; }
    u32 read(i16* dst, u32 frames) override {
        const u32 n = std::min(frames, left_);
        for (u32 i = 0; i < n; i++) dst[i] = next_++;
        left_ -= n;
        return n;
    }

    bool ended() const override { return left_ == 0; }

private:
    i16 next_;
    u32 left_;
};

}  // namespace

// The echo (Sound/SLib/Mixer/AuxBus.h): an impulse comes back once per delay, each repeat the feedback times the last,
// at the aux voice's wet gain, and not before the delay
int selfTestEcho() {
    int failures = 0;
    LyN::Sound::Echo echo(48000);
    LyN::Sound::EchoSettings settings;

    settings.enabled = true;
    settings.wetGain = 0.5f;
    settings.delayMs = 300.0f;
    settings.feedback = 0.5f;
    echo.set(settings);
    const u32 frames = 48000 * 2;
    std::vector<f32> sends(size_t(frames) * 2, 0.0f), out(size_t(frames) * 2, 0.0f);
    sends[0] = 1.0f;  // left only
    echo.process(out.data(), sends.data(), frames);
    const size_t delay = 14400;
    auto at = [&](size_t frame, int ch) { return out[frame * 2 + size_t(ch)]; };
    const bool first = std::fabs(at(delay, 0) - 0.5f) < 1e-6f && std::fabs(at(2 * delay, 0) - 0.25f) < 1e-6f &&
                       std::fabs(at(3 * delay, 0) - 0.125f) < 1e-6f && at(delay, 1) == 0.0f;
    bool quiet = true;

    for (size_t f = 0; f < frames; f++)
        if (f % delay != 0 && at(f, 0) != 0.0f) quiet = false;
    quiet = quiet && at(0, 0) == 0.0f;
    std::printf("echo 300 ms, feedback 0.5, wet 0.5: repeats %s (%.3f %.3f %.3f), nothing between them or before %s\n",
                first ? "yes" : "NO", at(delay, 0), at(2 * delay, 0), at(3 * delay, 0), quiet ? "yes" : "NO");
    failures += !first || !quiet;

    return failures;
}

// --selftest-keyed-probes: the keyed propagation probes (0x5CFC50, 0x5D06E0, 0x5D00C0): the sounds that follow one object
// share one probe, which outlives the last of them by the grace time and is taken back by a new sound; 0x40 of them at
// most, a full table refusing a new object unless a probe waits on the grace list; the object's death frees its probes
int selfTestKeyedProbes(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) failures++;
    };

    // A set whose filter insert has the propagation flag and whose category has no polyphony limit (64 of them play at once)
    u32 key = 0;
    for (const auto& a : lib.archives())
        for (const LyN::BigFile::Entry& e : a->entries()) {
            if (key || e.name.size() < 4 || e.name.substr(e.name.size() - 4) != ".set") continue;
            const auto set = system.set(e.key);
            const LyN::Sound::Insert* filter = set ? set->insert(LyN::Sound::Insert::kFilter) : nullptr;
            if (!filter || !(filter->insertFlag & LyN::Sound::Insert::kFilterPropagation)) continue;
            if (set->category != 0 || set->playingLimitation != 0 || set->playingMax != 0) continue;
            if (set->loops() || set->fileCount == 0) continue;
            key = e.key;
        }
    expect(key != 0, "a test set with the propagation flag and no limits is there");
    if (!key) return 1;
    system.setPropagationInterfaces(nullptr, nullptr);
    auto follow = [&](const void* object) {
        LyN::Sound::PlayParams params;
        params.positioned = true;
        const LyN::Sound::System::InstanceId id = system.play(key, u32(LyN::Sound::SlibType::Set), params);
        if (id) system.followObject(id, object, nullptr, 0xFF, true);

        return id;
    };

    auto settle = [&](f32 seconds) {
        for (int i = 0; i < int(seconds * 60.0f); i++) system.update(1.0f / 60);
    };

    const f32 grace = system.propagationGrace();
    expect(grace > 4.9f && grace < 5.1f, "the config's grace time is 5 s");
    int objects[80];
    {
        // SA-035: a deferred play (SLib's flag 0x20: the kits' player, SND_Play) starts at the next update, so the follow
        // that comes right after it (0x5C82B0 tests the instance's flag 0x80000, which the filter insert's start event
        // sets) joins no keyed probe; a follow of the started instance does
        LyN::Sound::PlayParams params;
        params.positioned = true;
        params.deferred = true;
        const LyN::Sound::System::InstanceId late = system.play(key, u32(LyN::Sound::SlibType::Set), params);
        if (late) system.followObject(late, &objects[75], nullptr, 0xFF, true);
        expect(late && system.keyedProbeCount() == 0 && !system.probeFollowsKeyed(late),
               "a follow before a deferred play's start joins no keyed probe");
        system.update(1.0f / 60);
        expect(system.keyedProbeCount() == 0 && !system.probeFollowsKeyed(late),
               "...the started instance has its own probe");
        system.followObject(late, &objects[75], nullptr, 0xFF, true);
        expect(system.keyedProbeCount() == 0,
               "...a follow of the same object changes nothing (0x5C82B0 tests the position object)");
        system.followObject(late, &objects[76], nullptr, 0xFF, true);
        expect(system.keyedProbeCount() == 1 && system.probeFollowsKeyed(late),
               "a follow of the started instance to another object joins its keyed probe");
        system.destroy(late);
        settle(6.0f);
        expect(system.keyedProbeCount() == 0 && system.keyedGraceCount() == 0,
               "...and it goes with the instance after the grace time");
    }

    const void* x = &objects[0];
    LyN::Sound::System::InstanceId a = follow(x), b = follow(x);
    expect(a && b && system.keyedProbeCount() == 1, "two sounds that follow one object share one keyed probe");
    expect(system.probeFollowsKeyed(a) && system.probeFollowsKeyed(b), "...and follow it");
    system.destroy(a);
    settle(0.1f);
    expect(system.keyedProbeCount() == 1 && system.keyedGraceCount() == 0,
           "one of them going leaves the probe with the other");
    system.destroy(b);
    settle(0.1f);
    expect(system.keyedProbeCount() == 1 && system.keyedGraceCount() == 1,
           "the last one going puts the probe on the grace list");
    settle(3.0f);
    expect(system.keyedProbeCount() == 1, "...where it stays for the grace time");
    const LyN::Sound::System::InstanceId c = follow(x);
    expect(c && system.keyedProbeCount() == 1 && system.keyedGraceCount() == 0,
           "a new sound of the object takes it back");
    system.destroy(c);
    settle(0.1f);
    expect(system.keyedGraceCount() == 1, "...and it waits again");
    settle(5.2f);
    expect(system.keyedProbeCount() == 0, "the grace time out, the probe is freed");

    // slib::ai vt+0x150 (0xC33640 -> 0x5CD200, the door shake's call): a probe made ahead of any sound
    system.keyedWarm(&objects[70], 0xFF, nullptr);
    expect(system.keyedProbeCount() == 1 && system.keyedGraceCount() == 1,
           "a probe made ahead (vt+0x150) waits on the grace list");
    system.keyedWarm(&objects[70], 0xFF, nullptr);
    expect(system.keyedProbeCount() == 1, "...and asking again for the same object makes no second");
    const LyN::Sound::System::InstanceId warm = follow(&objects[70]);
    expect(warm && system.keyedProbeCount() == 1 && system.keyedGraceCount() == 0 && system.probeFollowsKeyed(warm),
           "the first sound that follows the object takes it back");
    system.destroy(warm);
    settle(0.1f);
    expect(system.keyedGraceCount() == 1, "...and it waits again when the sound goes");
    settle(5.2f);
    expect(system.keyedProbeCount() == 0, "a probe nothing took is freed when the grace time runs out");
    for (int i = 0; i < 10; i++) system.keyedWarm(&objects[10 + i], 0xFF, nullptr);
    system.keyedWarm(&objects[20], 0xFF, nullptr);
    expect(system.keyedProbeCount() == 10 && system.keyedGraceCount() == 10,
           "the grace list takes 10 (0x5CF550): an 11th is refused");
    settle(5.2f);
    expect(system.keyedProbeCount() == 0, "...and they all go when the time is out");

    // 0x40 objects fill the table; a 65th is refused (its sound keeps its own probe)
    std::vector<LyN::Sound::System::InstanceId> ids;
    for (int i = 0; i < 64; i++) ids.push_back(follow(&objects[i]));
    expect(system.keyedProbeCount() == 64, "64 objects, 64 keyed probes");
    const LyN::Sound::System::InstanceId extra = follow(&objects[64]);
    expect(extra && system.keyedProbeCount() == 64 && !system.probeFollowsKeyed(extra),
           "a 65th sound gets no probe while 64 are live (the instance cap, 0x5CFBA0)");
    system.destroy(ids[3]);
    settle(0.1f);
    const LyN::Sound::System::InstanceId again = follow(&objects[65]);
    expect(system.keyedProbeCount() == 64 && system.probeFollowsKeyed(again),
           "a probe on the grace list is freed for a new object");

    // an object's death frees its probes and the sets that followed them go back to their own
    system.objectEvent(LyN::Sound::System::ObjectEvent::Destroyed, &objects[5]);
    expect(system.keyedProbeCount() == 63 && !system.probeFollowsKeyed(ids[5]),
           "an object's death frees its keyed probe and its sounds' follow");

    // 0x5CD200 makes room as 0x5CFC50 does: at 0x40 live probes it frees one on the grace list, with none there is no room
    for (int i = 10; i < 15; i++) system.destroy(ids[i]);  // five probes to the grace list (the instances are gone)
    settle(0.1f);
    expect(system.keyedProbeCount() == 63 && system.keyedGraceCount() == 5, "five probes wait on the grace list");
    system.keyedWarm(&objects[66], 0xFF, nullptr);
    expect(system.keyedProbeCount() == 64 && system.keyedGraceCount() == 6, "a probe made ahead takes the 64th place");
    system.keyedWarm(&objects[67], 0xFF, nullptr);
    expect(system.keyedProbeCount() == 64 && system.keyedGraceCount() == 6,
           "the next one frees the one with the least time left");
    const LyN::Sound::System::InstanceId held = follow(&objects[67]);
    expect(held && system.probeFollowsKeyed(held) && system.keyedGraceCount() == 5,
           "...and a sound of that object takes it");

    // the instance's vt+0x1C (0x5C8370 -> 0x5D01C0 with no object, 0x5D58A0): a position set ends the follow, the keyed
    // probe is let go of and the sound's own probe runs at the position (the localizers of the sound kits do this); the
    // position the object's follow gives (the instance's +0x9C) leaves it
    const LyN::Sound::System::InstanceId moved = follow(&objects[70]), carried = follow(&objects[71]);
    expect(moved && carried && system.probeFollowsKeyed(moved) && system.probeFollowsKeyed(carried),
           "two more sounds follow their objects");
    const size_t graced = system.keyedGraceCount();  // (the freed instances' probes wait there)
    system.setPosition(moved, {1.0f, 2.0f, 3.0f});
    system.followPosition(carried, {4.0f, 5.0f, 6.0f});
    expect(!system.probeFollowsKeyed(moved) && system.keyedGraceCount() == graced + 1,
           "a position set ends the follow: its keyed probe is let go of (the grace list)");
    expect(system.probeFollowsKeyed(carried) && system.keyedGraceCount() == graced + 1,
           "the object's own follow keeps its probe");

    return failures ? 1 : 0;
}

// --selftest-propagation-followers: a probe's perceived point (0x5D0310, the listener's plane: it turns towards the point the
// path gives by what the config's +0x20 does not keep of the angle) and the followers by angle (0x5CF960 joins the first
// leader within the config's 15 degrees, only while both results are paths; 0x5CD610 takes the leader's direction at its
// own distance and lets go after the config's 2 s)
int selfTestPropagationFollowers(LyN::Sound::System& system) {
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) failures++;
    };

    LyN::Sound::Propagation propagation(system.propagationConfig());
    const LyN::Sound::Propagation::Config& c = propagation.config();
    std::printf(
        "config: perceived angle %.3f distance %.3f, follow every %.2f s for %.2f s within %.1f degrees, height %.3f\n",
        c.perceivedAngle, c.perceivedDistance, c.followInterval, c.followTime, c.followAngle, c.listenerHeight);
    const f32 pi = 3.14159265f;

    // The point heard 10 m east, the path pointing north: it turns towards it by (1 - angle share) of 90 degrees
    {
        Gear::Vec3 perceived{10, 0, 0};
        propagation.perceive(perceived, {0, 10, 0}, {10, 0, 1.5f}, {0, 0, 0});
        const f32 angle = std::atan2(perceived.y, perceived.x) * 180.0f / pi;
        const f32 wanted = (1.0f - c.perceivedAngle) * 90.0f;
        expect(std::fabs(angle - wanted) < 0.01f,
               "the perceived point turns towards the target by (1 - the angle share) of the angle");
        expect(std::fabs(std::hypot(perceived.x, perceived.y) - 10.0f) < 0.01f,
               "...at the same distance when the target is as far");
        expect(perceived.z == 1.5f, "...at the source's height");
        Gear::Vec3 south{10, 0, 0};
        propagation.perceive(south, {0, -10, 0}, {10, 0, 1.5f}, {0, 0, 0});
        expect(std::fabs(std::atan2(south.y, south.x) * 180.0f / pi + wanted) < 0.01f,
               "...and the other way for a target the other side");
        Gear::Vec3 far{10, 0, 0};
        propagation.perceive(far, {0, 20, 0}, {10, 0, 1.5f}, {0, 0, 0});
        const f32 scale = ((400.0f - 100.0f) * c.perceivedDistance + 100.0f) / 100.0f;
        expect(std::fabs(std::hypot(far.x, far.y) - 10.0f * scale) < 0.01f,
               "...and its distance changes by the config's share of the change of squared distance");
    }

    // The followers by angle
    auto probe = [&](f32 degrees, f32 distance, u32 result) {
        LyN::Sound::Propagation::Probe p;
        p.listener = {0, 0, 0};
        const f32 radians = degrees * pi / 180.0f;
        p.perceived = {distance * std::cos(radians), distance * std::sin(radians), 0};
        p.source = p.perceived;
        p.result = result;
        p.state = 5;

        return p;
    };

    std::vector<LyN::Sound::Propagation::Probe*> leaders;
    LyN::Sound::Propagation::Probe first = probe(0, 10, 0), near = probe(10, 14, 1), far = probe(40, 8, 0),
                                   clear = probe(5, 6, 3), blocked = probe(2, 9, 2);

    propagation.join(first, leaders);
    expect(leaders.size() == 1 && first.leading && !first.leader, "a probe with no leader to follow leads");
    propagation.join(near, leaders);
    expect(near.leader == &first && near.fresh && !near.leading && leaders.size() == 1,
           "one within 15 degrees of a leader follows it");
    propagation.join(far, leaders);
    expect(!far.leader && far.leading && leaders.size() == 2, "one 40 degrees off leads");
    propagation.join(clear, leaders);
    expect(!clear.leader && clear.leading, "a clear line (result 3) follows none and leads");
    propagation.join(blocked, leaders);
    expect(blocked.leader == &first,
           "...but one whose result is a path follows the first leader in range, not the clear one");

    // Following: the leader's direction at the follower's own distance, its result and listener
    first.listener = {1, 2, 0};
    first.perceived = {1, 2 + 10, 0};  // due north of its listener
    near.perceived = {1 + 14, 2, 0};
    near.source = {20, 5, 0};
    near.timer = 0;
    propagation.follow(near, first, 0.5f);
    expect(near.leader == &first && std::fabs(near.perceived.x - 1) < 1e-4f &&
               std::fabs(near.perceived.y - (2 + 14)) < 1e-4f,
           "a follower is put on its leader's direction from the leader's listener, at its own distance");
    expect(near.listener.x == 1 && near.listener.y == 2 && near.result == first.result,
           "...with the leader's listener and result");
    expect(std::fabs(near.distance - std::hypot(19.0f, 3.0f)) < 1e-4f,
           "...and its distance is its source's from that listener");
    propagation.follow(near, first, c.followTime);
    expect(!near.leader, "after the config's follow time it lets go");
    near.leader = &first;
    first.result = 3;
    propagation.follow(near, first, 0.01f);
    expect(!near.leader, "a leader whose line turned clear lets go of its followers");

    return failures ? 1 : 0;
}

// --selftest-object-events: SLib's object events (0xC31AA0 cases 0xE .. 0x12, 0x5E6C10 ..): a sound that follows an object
// is stopped or held by its set's flags (us_Flags 0x100 / 0x200 / 0x400 for the object's death and apply, 0x800 / 0x1000
// for its sector), and an event for another object leaves it alone
int selfTestObjectEvents(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) failures++;
    };

    using Event = LyN::Sound::System::ObjectEvent;
    const int object = 0, other = 0;  // two addresses to stand for objects
    const void* thing = &object;
    const void* another = &other;

    auto start = [&](const char* name, const void* follows) {
        const u32 key = findByName(lib, name, ".set");
        LyN::Sound::PlayParams params;
        params.positioned = true;
        const LyN::Sound::System::InstanceId id = key ? system.play(key, u32(LyN::Sound::SlibType::Set), params) : 0;
        if (id) system.trackObject(id, follows);
        for (int i = 0; i < 3; i++) system.update(1.0f / 60);

        return id;
    };

    // (a stop request: what SND_InstanceStop and the events make; the sound may play on for its release or its file's end)
    auto stopped = [&](LyN::Sound::System::InstanceId id) { return system.stopRequested(id); };

    // 0x200: stopped when the object stops applying (0xF)
    LyN::Sound::System::InstanceId id = start("Mus_Gen_Menu_Screen_Start_Lp", thing);
    expect(id && system.playing(id), "a flag 0x200 set plays");
    system.objectEvent(Event::Deactivated, another);
    expect(system.playing(id) && system.instancePauseFlags(id) == 0 && !stopped(id),
           "the event of another object leaves it alone");
    system.objectEvent(Event::SectorInactive, thing);
    expect(system.playing(id) && system.instancePauseFlags(id) == 0,
           "the sector event is not its (0x800 / 0x1000 are clear)");
    system.objectEvent(Event::Deactivated, thing);
    expect(stopped(id), "the object's apply going off (0xF) stops it");

    // 0x300: the object's death (0xE) stops it
    id = start("GPE_Door_Metal_Shutter_Safehouse_Slide_Lp", thing);
    expect(id && system.playing(id), "a flag 0x300 set plays");
    system.objectEvent(Event::Destroyed, thing);
    expect(stopped(id), "the object's death (0xE) stops it (flag 0x100)");

    // 0x1000: held while the object's sector is inactive (0x11), released with it (0x12)
    id = start("Amb_Sfx_Neon_Buzz_Lp_02", thing);
    expect(id && system.playing(id) && system.instancePauseFlags(id) == 0, "a flag 0x1000 set plays");
    system.objectEvent(Event::Deactivated, thing);
    expect(system.instancePauseFlags(id) == 0, "its apply going off does nothing (flags 0x200 / 0x400 clear)");
    system.objectEvent(Event::SectorInactive, thing);
    expect((system.instancePauseFlags(id) & 0x400) != 0, "its sector going inactive (0x11) holds it (0x400)");
    system.objectEvent(Event::SectorActive, thing);
    expect(system.instancePauseFlags(id) == 0 && system.playing(id), "its sector going active (0x12) releases it");
    system.destroy(id);

    // 0x800: stopped when the sector goes inactive
    id = start("Amb_Sfx_LowRumble_Mines_Lp", thing);
    expect(id && system.playing(id), "a flag 0x800 set plays");
    expect(!stopped(id), "...and it is not stopped before the event");
    system.objectEvent(Event::SectorInactive, thing);
    expect(stopped(id), "its sector going inactive (0x11) stops it");

    // a set without the flags is not touched by any of the events
    id = start("Wea_Imp_Bullet_Dirt", thing);
    for (Event e : {Event::Deactivated, Event::SectorInactive, Event::Destroyed}) system.objectEvent(e, thing);
    expect(id && system.instancePauseFlags(id) == 0 && !stopped(id),
           "a set without the flags is neither held nor stopped");

    return failures ? 1 : 0;
}

// --selftest-mic-angle: the sets' insert type 27 (0x5F6450): a zombie voice heard from the front, the side and behind the
// listener at one distance gets the micro's angle curves (Curves_Mic_Vol: 0 dB in front, -12 dB behind, Curves_Mic_Filt:
// 20 kHz in front, 5 kHz behind) on top of its distance law; a set without the insert does not
int selfTestMicAngle(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) failures++;
    };

    // The first shipped set with the insert and a 3D volume (a Zmb_ voice), and one with a 3D volume but no insert
    u32 withKey = 0, withoutKey = 0;
    u32 withCount = 0;
    std::vector<u32> candidates;

    for (const auto& a : lib.archives())
        for (const LyN::BigFile::Entry& e : a->entries()) {
            if (e.name.size() < 4 || e.name.substr(e.name.size() - 4) != ".set") continue;
            const auto set = system.set(e.key);
            if (!set || !set->insert(LyN::Sound::Insert::kVolume3d)) continue;
            if (set->insert(LyN::Sound::Insert::kMicAngle)) {
                withCount++;

                // (a set with a propagation probe is silent until its probe has a result, which this tool has no
                // physics world to give)
                const LyN::Sound::Insert* filter = set->insert(LyN::Sound::Insert::kFilter);
                const bool probed = filter && (filter->insertFlag & LyN::Sound::Insert::kFilterPropagation);
                if (!probed && e.name.rfind("Zmb_", 0) == 0) candidates.push_back(e.key);
            } else if (!withoutKey && e.name.rfind("Wea_", 0) == 0) {
                withoutKey = e.key;
            }
        }
    expect(!candidates.empty() && withoutKey && withCount > 100,
           "the data has sets with the angle insert (Zmb_ voices) and sets without");
    const LyN::Sound::MicroConfig& micros = system.microConfig();
    expect(!micros.micros.empty() && micros.micros[0].hasAngleInsert,
           "micro 0 has the type 1 insert (Curves_Mic_Vol / _Filt)");
    if (failures) return 1;
    const auto volume = system.curve(micros.micros[0].angleInsert.volumeAngle);
    const auto filter = system.curve(micros.micros[0].angleInsert.filterAngle);
    expect(volume && filter && !micros.micros[0].angleInsert.volumeDistance,
           "the angle curves load, the distance curves are none");

    // The listener at the origin looking along +Y; the source 5 m away at 0, 90 and 180 degrees
    LyN::Sound::Listener listener;
    listener.position = {0, 0, 0};
    listener.forward = {0, 1, 0};
    listener.up = {0, 0, 1};
    system.setListener(listener);
    struct Place {
        const char* name;
        f32 angle;
        Gear::Vec3 at;
    };

    const Place places[3] = {{"front", 0, {0, 5, 0}}, {"side", 90, {5, 0, 0}}, {"behind", 180, {0, -5, 0}}};
    auto hear = [&](u32 key, Gear::Vec3 at, i32& level, u32& cutoff) {
        LyN::Sound::PlayParams params;
        params.positioned = true;
        params.position = at;
        const LyN::Sound::System::InstanceId id = system.play(key, u32(LyN::Sound::SlibType::Set), params);
        for (int frame = 0; frame < 20; frame++) system.update(1.0f / 60);  // (a voice starts after its delay)
        level = -100000;
        cutoff = 20000;
        for (const auto& voice : system.voices(id))
            if (!voice.snapshot) {
                level = std::max(level, voice.level);
                cutoff = std::min(cutoff, voice.lowpass);
            }
        system.destroy(id);

        return id != 0;
    };

    // The first candidate that is audible 5 m in front (the loops and one-shots of the flies, steps and cloth)
    for (u32 key : candidates) {
        i32 l;
        u32 c;
        if (hear(key, places[0].at, l, c) && l > -6000) {
            withKey = key;
            break;
        }
    }

    std::printf("  zombie set %s, weapon set %s, %u sets with the insert\n", lib.nameOf(withKey).c_str(),
                lib.nameOf(withoutKey).c_str(), withCount);
    expect(withKey != 0, "a zombie set with the insert is audible");
    if (!withKey) return 1;
    i32 level[2][3];
    u32 cutoff[2][3];
    for (int k = 0; k < 3; k++) {
        expect(hear(withKey, places[k].at, level[0][k], cutoff[0][k]), "the zombie voice plays");
        expect(hear(withoutKey, places[k].at, level[1][k], cutoff[1][k]), "the weapon sound plays");
    }

    for (int k = 0; k < 3; k++)
        std::printf("  %s: zombie voice %d mB %u Hz, weapon %d mB %u Hz\n", places[k].name, level[0][k], cutoff[0][k],
                    level[1][k], cutoff[1][k]);
    for (int k = 1; k < 3; k++) {
        const f32 x = std::clamp(places[k].angle, volume->minX, volume->maxX);
        const i32 wantLevel = LyN::Sound::roundAway(volume->evaluate(x) * 100.0f);
        const i32 gotLevel = level[0][k] - level[0][0];

        std::printf("  %s: level %+d mB against the front (the curve says %+d), cutoff %u Hz (front %u)\n",
                    places[k].name, gotLevel, wantLevel, cutoff[0][k], cutoff[0][0]);
        expect(std::abs(gotLevel - wantLevel) <= 2, "the level moves by the volume curve's value");
        const u32 wantCut = u32(filter->evaluate(std::clamp(places[k].angle, filter->minX, filter->maxX)));
        expect(cutoff[0][k] <= wantCut + 1, "the cutoff is at most the filter curve's value");
        expect(std::abs(level[1][k] - level[1][0]) <= 2, "a set without the insert is not moved by the angle");
    }

    expect(level[0][2] - level[0][0] <= -1000, "behind the listener the voice is at least 10 dB down");
    expect(cutoff[0][2] <= 5001 && cutoff[0][0] > 5001, "behind it is low-passed to 5 kHz, in front it is not");
    return failures ? 1 : 0;
}

// --selftest-mix-state: the group counts the sound kits' mode 7 reads (0x5C8A20 counts an updated set instance on its
// bus, 0x5DF210 adds a group's count to every group above it and commits them) and the custom limit's registry
// (0x6E1690: the play count plus what the kit registered before, against the limit)
int selfTestMixState(const LyN::BigFile::Library& lib, LyN::Sound::System& system) {
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) failures++;
    };

    const u32 line = findByName(lib, "VO_ACT3_M15_FD_11_DRKNI_LOG_0007511", ".set");  // a dialogue line, bus 35
    const auto set = system.set(line);
    expect(line && set && set->group == 35, "the test line is on bus 35 (DIALOG_WITH_DUCKING)");
    expect(!system.groupActive(35) && !system.groupActive(4), "no group is active before a sound plays");
    const LyN::Sound::System::InstanceId id = system.play(line, u32(LyN::Sound::SlibType::Set));
    expect(id != 0, "the line plays");
    expect(!system.groupActive(35), "the count is committed by the update, not by the play");
    system.update(1.0f / 60);
    expect(system.groupActive(35), "after an update the line's bus is active");
    expect(system.groupActive(4), "and the DIALOGS bus above it");
    expect(!system.groupActive(34), "not DIALOG_NO_DUCKING beside it");
    system.destroy(id);
    system.update(1.0f / 60);
    expect(!system.groupActive(35) && !system.groupActive(4), "after the line ends the next update clears them");
    expect(!system.groupActive(64) && !system.groupActive(0xFFFFFFFFu), "a group past 63 is never active");

    // The signal insert's end (event 5, 0x5F6DA0, sent by the set instance's release 0x5C83C0): a set with a signal
    // insert raises its signal while it plays and drops it as the instance is destroyed, not at the next update
    const u32 shot = findByName(lib, "Wea_ShotGun_Shoot_Gen", ".set");
    const auto shotSet = system.set(shot);
    expect(shot && shotSet && shotSet->insert(LyN::Sound::Insert::kSignal),
           "the shotgun's shot set carries a signal insert");
    const LyN::Sound::System::InstanceId signalId = system.play(shot, u32(LyN::Sound::SlibType::Set));
    expect(signalId != 0 && system.signalTest(0xFFFF, 0), "while it plays its signal is raised");
    system.destroy(signalId);
    expect(!system.signalTest(0xFFFF, 0), "the destroy drops the signal at once (0x5C72B0 releases the set first)");
    system.update(1.0f / 60);

    // The custom limit: a kit that has played once (count 1) against a limit of 1: the first test adds nothing yet
    // registered, the next ones add its count again (the registry is the cumulative total)
    expect(system.customLimitHolds(0x1234, 0, 1), "custom limit: count 0 holds (total 0)");
    expect(system.customLimitHolds(0x1234, 1, 1), "custom limit: count 1 holds (total 1)");
    expect(!system.customLimitHolds(0x1234, 1, 1), "custom limit: the same count again does not (total 2 > 1)");
    expect(system.customLimitHolds(0x4321, 1, 1), "custom limit: another kit's total starts again");

    return failures ? 1 : 0;
}

int selfTestChain() {
    int failures = 0;
    for (const u32 piece : {1u, 7u, 1000u}) {
        LyN::Sound::ChainSource chain(1, 32000);
        chain.push(std::make_shared<RampSource>(0, 100), 0);
        chain.pushSilence(10, 1);
        chain.push(std::make_shared<RampSource>(200, 50), 1);
        chain.push(std::make_shared<RampSource>(300, 5), 2);
        std::vector<i16> all;
        std::vector<i16> block(piece);
        u32 earlyEnd = 0;

        for (int guard = 0; guard < 1000; guard++) {
            if (chain.ended()) earlyEnd++;
            const u32 n = chain.read(block.data(), piece);
            all.insert(all.end(), block.begin(), block.begin() + n);
            if (n == 0) break;
        }

        // before it is sealed the queue only starves; once sealed it ends
        const bool unsealedEnded = chain.ended();
        chain.seal();
        std::vector<i16> expect;
        for (i16 i = 0; i < 100; i++) expect.push_back(i);
        for (int i = 0; i < 10; i++) expect.push_back(0);
        for (i16 i = 200; i < 250; i++) expect.push_back(i);
        for (i16 i = 300; i < 305; i++) expect.push_back(i);
        const bool same = all == expect;
        const bool ends = chain.ended();
        std::printf(
            "chain read in %u-frame pieces: %zu frames, gapless %s, ends when sealed %s, never ended early %s\n", piece,
            all.size(), same ? "yes" : "NO", ends ? "yes" : "NO", !unsealedEnded && earlyEnd == 0 ? "yes" : "NO");
        failures += !same || !ends || unsealedEnded || earlyEnd != 0;
    }

    // a flush keeps the segment playing and drops what's queued; a cut drops that too
    {
        LyN::Sound::ChainSource chain(1, 32000);
        chain.push(std::make_shared<RampSource>(0, 100), 4);
        chain.push(std::make_shared<RampSource>(500, 100), 5);
        std::vector<i16> block(40);
        chain.read(block.data(), 40);
        const bool playingSlot = chain.playingSlot() == 4 && chain.queued() == 1;
        chain.flush();
        chain.push(std::make_shared<RampSource>(900, 10), 6);
        chain.seal();
        std::vector<i16> rest(200);
        const u32 n = chain.read(rest.data(), 200);
        const bool flushed = n == 70 && rest[0] == 40 && rest[59] == 99 && rest[60] == 900 && rest[69] == 909;
        LyN::Sound::ChainSource cut(1, 32000);

        cut.push(std::make_shared<RampSource>(0, 100), 4);
        cut.read(block.data(), 40);
        cut.cut();
        cut.push(std::make_shared<RampSource>(700, 3), 7);
        cut.seal();
        std::vector<i16> after(10);
        const u32 m = cut.read(after.data(), 10);
        const bool cutOk = m == 3 && after[0] == 700 && cut.ended();

        std::printf(
            "chain flush keeps the playing file and drops the queue %s (playhead in slot 4 with one queued %s), cut drops "
            "everything %s\n",
            flushed ? "yes" : "NO", playingSlot ? "yes" : "NO", cutOk ? "yes" : "NO");
        failures += !flushed || !playingSlot || !cutOk;
    }

    std::printf(failures ? "chain self-test FAILED\n" : "chain self-test passed\n");
    return failures ? 1 : 0;
}

}  // namespace Host::Tools
