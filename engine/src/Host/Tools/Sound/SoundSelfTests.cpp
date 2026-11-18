// The sound tool's self tests (zd_sound --selftest-...): small scenarios that play real sets of the shipped data, or
// synthetic sources, through LyN::Sound::System and compare what the system holds with the numbers the exe's code gives
// (the address in each line). Each returns 0 when every check holds and prints one "ok" / "FAIL" line per check.
//   echo                  the aux echo's repeats (Sound/SLib/Mixer/AuxBus.h)
//   keyed probes          the propagation probes that sounds following one object share (0x5CFC50, 0x5D06E0, 0x5D00C0)
//   propagation followers a probe's perceived point and the followers by angle (0x5D0310, 0x5CF960, 0x5CD610)
//   object events         SLib's object events stopping or holding a followed sound (0xC31AA0 cases 0xE .. 0x12)
//   mic angle             the sets' insert type 27 (0x5F6450): the micro's angle curves
//   mix state             the group counts of the sound kits' mode 7 and the custom play limits (0x5C8A20, 0x6E1690)
//   chain                 the chain source's queue (Sound/SLib/Resources/ChainSource.h)
// Specified by docs/sound_audit/gaps.md (the scenario of each check names its gap).
// Was: part of the old sound.cpp (selfTestEcho ... selfTestChain, RampSource).
#include "Tools/Sound/SoundCommon.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "Sound/SLib/Mixer/AuxBus.h"
#include "Sound/SLib/Resources/ChainSource.h"
#include "Sound/SLib/Resources/Set.h"
#include "Sound/SLib/System/Propagation.h"
#include "Sound/SoundWorld.h"

namespace Host::Tools {

namespace {

// One update of a 60 Hz frame, and how many of them a second holds
constexpr f32 kUpdateStep = 1.0f / 60;
constexpr f32 kUpdatesPerSecond = 60.0f;

// The chain source's test format: one channel at 32 kHz
constexpr u32 kChainSampleRate = 32000;

// The echo scenario: two seconds at 48 kHz with a 300 ms delay (14400 frames)
constexpr u32 kEchoSampleRate = 48000;
constexpr size_t kEchoDelayFrames = 14400;

// The keyed probes: the table holds 0x40 probes (the instance cap, 0x5CFBA0) and the grace list 10 (0x5CF550); the
// scenario's objects are the slots of one array, each scenario using its own
constexpr int kKeyedProbeTableSize = 64;
constexpr int kGraceListSize = 10;
constexpr int kObjectSlots = 80;
constexpr int kDeferredObject = 75;  // the deferred play follows this one, then...
constexpr int kOtherObject = 76;  // ...this other one
constexpr int kWarmObject = 70;  // the probe made ahead (vt+0x150)
constexpr int kWarmFillFirst = 10;  // ten more probes made ahead fill the grace list...
constexpr int kWarmRefused = 20;  // ...and one more is refused
constexpr int kRefusedObject = 64;  // the 65th sound, refused its probe
constexpr int kFreshObject = 65;  // the object a grace-list probe is freed for
constexpr int kDyingObject = 5;  // the object whose death frees its probe
constexpr int kReusedProbeSlot = 3;  // the instance whose probe goes to the grace list for the new object
constexpr int kGraceFirst = 10;  // five instances let go together: their probes wait on the grace list
constexpr int kGraceCount = 5;
constexpr int kMakeAheadObject = 66;  // a probe made ahead takes the 64th place
constexpr int kMakeAheadNext = 67;  // the next one frees the one with the least time left
constexpr int kMovedObject = 70;  // a position set ends this one's follow
constexpr int kCarriedObject = 71;  // the object's own follow keeps this one

// The settle times (seconds of updates) of the keyed probe scenarios, against the config's 5 s grace time
constexpr f32 kSettleBriefly = 0.1f;
constexpr f32 kSettleWithinGrace = 3.0f;
constexpr f32 kSettlePastGraceTime = 5.2f;
constexpr f32 kSettleDeferred = 6.0f;

// The grace time the shipped config gives the keyed probes, in seconds (checked within 0.1)
constexpr f32 kGraceSecondsLow = 4.9f;
constexpr f32 kGraceSecondsHigh = 5.1f;

// The length of the ".set" suffix that picks the sets out of the archives' entries
constexpr size_t kSetSuffixLength = 4;

// The propagation followers' test point: a source 10 m east of the listener with the listener's height 1.5 m
constexpr f32 kPerceivedDistance = 10.0f;
constexpr f32 kSourceHeight = 1.5f;
constexpr f32 kTolerance = 0.01f;  // degrees for the angles, metres for the distances

// The squared distances of the perceived-distance check (the target at 20 m against 10 m): 400 against 100
constexpr f32 kSquaredFar = 400.0f;
constexpr f32 kSquaredNear = 100.0f;

// The mic angle scenario: a voice heard 5 m from the listener at 0, 90 and 180 degrees
constexpr int kPlaceCount = 3;
constexpr f32 kPlaceDistance = 5.0f;
constexpr int kZombieVoice = 0;  // the rows of level / cutoff: the zombie voice (with the insert)...
constexpr int kWeaponSound = 1;  // ...and the weapon sound (without it)
constexpr int kHearFrames = 20;  // updates before the voices are read (a voice starts after its delay)
constexpr i32 kNoLevel = -100000;  // below any level in millibel: no voice was heard
constexpr u32 kOpenCutoffHz = 20000;  // the low-pass cutoff that filters nothing
constexpr i32 kAudibleLevel = -6000;  // a candidate is audible 5 m in front above this level, in millibel
constexpr u32 kMinSetsWithInsert = 100;  // the data has more than this many sets with the angle insert
constexpr int kLevelToleranceMb = 2;  // the level moves by the curve's value within this many millibel
constexpr f32 kMillibelPerDecibel = 100.0f;  // the volume curve is in dB, the level in millibel
constexpr i32 kBehindDropMb = -1000;  // behind the listener the voice is at least 10 dB down
constexpr u32 kBehindCutoffHz = 5001;  // behind it is low-passed to 5 kHz (a hertz of margin)

// The mix state scenario: the buses of the sound kits' mode 7 (the DIALOG_WITH_DUCKING bus 35 under the DIALOGS bus 4,
// the DIALOG_NO_DUCKING bus 34 beside it) and a group number past the 64 groups
constexpr u32 kBusDialogWithDucking = 35;
constexpr u32 kBusDialogs = 4;
constexpr u32 kBusDialogNoDucking = 34;
constexpr u32 kGroupPastRange = 64;
constexpr u32 kAllTracks = 0xFFFF;  // every signal track
constexpr u32 kKitWithLimit = 0x1234;  // two sound kits for the custom limit's registry
constexpr u32 kOtherKit = 0x4321;
constexpr u16 kCustomLimit = 1;

// The instance's pause flags: the object's sector is inactive (0x5E7010, cleared by 0x5E7490)
constexpr u32 kPauseSectorOff = 0x400;

// The chain scenario: three ramps of samples with a silence between the first two, read in pieces of 1, 7 and 1000
// frames. The ramp values count up from the first sample, so a gap or a repeat is visible
constexpr i16 kFirstRampStart = 0;
constexpr u32 kFirstRampLength = 100;
constexpr u32 kSilenceLength = 10;
constexpr i16 kSecondRampStart = 200;
constexpr u32 kSecondRampLength = 50;
constexpr i16 kThirdRampStart = 300;
constexpr u32 kThirdRampLength = 5;
constexpr int kReadGuard = 1000;  // reads of one piece before the scenario gives up

// The chain's slots (the segments' ids): the playing file and the queued ones
constexpr u32 kSlotFirst = 4;
constexpr u32 kSlotSecond = 5;
constexpr u32 kSlotAfterFlush = 6;
constexpr u32 kSlotAfterCut = 7;

// --selftest-chain: the chain's queue (Sound/SLib/Resources/ChainSource.h) hands its segments over without a gap, in
// one read or in many, a silence between two files included, and ends once it is sealed and drained
class RampSource final : public LyN::Sound::Source {
public:
    RampSource(i16 from, u32 length) : next_(from), left_(length) {}

    u32 channels() const override { return 1; }

    u32 sampleRate() const override { return kChainSampleRate; }

    bool ready() const override { return true; }

    u32 read(i16* destination, u32 frames) override {
        const u32 count = std::min(frames, left_);

        for (u32 i = 0; i < count; i++) destination[i] = next_++;
        left_ -= count;

        return count;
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
    LyN::Sound::Echo echo(kEchoSampleRate);
    LyN::Sound::EchoSettings settings;

    settings.enabled = true;
    settings.wetGain = 0.5f;
    settings.delayMs = 300.0f;
    settings.feedback = 0.5f;
    echo.set(settings);

    const u32 frames = kEchoSampleRate * 2;
    std::vector<f32> sends(size_t(frames) * 2, 0.0f);
    std::vector<f32> out(size_t(frames) * 2, 0.0f);

    sends[0] = 1.0f;  // left only
    echo.process(out.data(), sends.data(), frames);

    const size_t delay = kEchoDelayFrames;
    auto at = [&](size_t frame, int channel) { return out[frame * 2 + size_t(channel)]; };

    const bool repeatsAtDelay = std::fabs(at(delay, 0) - 0.5f) < 1e-6f && std::fabs(at(2 * delay, 0) - 0.25f) < 1e-6f &&
                                std::fabs(at(3 * delay, 0) - 0.125f) < 1e-6f && at(delay, 1) == 0.0f;
    bool quietElsewhere = true;

    for (size_t frame = 0; frame < frames; frame++) {
        if (frame % delay != 0 && at(frame, 0) != 0.0f) quietElsewhere = false;
    }

    quietElsewhere = quietElsewhere && at(0, 0) == 0.0f;
    std::printf("echo 300 ms, feedback 0.5, wet 0.5: repeats %s (%.3f %.3f %.3f), nothing between them or before %s\n",
                repeatsAtDelay ? "yes" : "NO", at(delay, 0), at(2 * delay, 0), at(3 * delay, 0),
                quietElsewhere ? "yes" : "NO");
    failures += !repeatsAtDelay || !quietElsewhere;

    return failures;
}

// --selftest-keyed-probes: the keyed propagation probes (0x5CFC50, 0x5D06E0, 0x5D00C0): the sounds that follow one object
// share one probe, which outlives the last of them by the grace time and is taken back by a new sound; 0x40 of them at
// most, a full table refusing a new object unless a probe waits on the grace list; the object's death frees its probes
int selfTestKeyedProbes(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) failures++;
    };

    // A set whose filter insert has the propagation flag and whose category has no polyphony limit (64 of them play at once)
    u32 key = 0;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (key || entry.name.size() < kSetSuffixLength ||
                entry.name.substr(entry.name.size() - kSetSuffixLength) != ".set")
                continue;

            const auto set = system.set(entry.key);
            const LyN::Sound::Insert* filter = set ? set->insert(LyN::Sound::Insert::kFilter) : nullptr;

            if (!filter || !(filter->insertFlag & LyN::Sound::Insert::kFilterPropagation)) continue;
            if (set->category != 0 || set->playingLimitation != 0 || set->playingMax != 0) continue;
            if (set->loops() || set->fileCount == 0) continue;
            key = entry.key;
        }
    }

    expect(key != 0, "a test set with the propagation flag and no limits is there");
    if (!key) return 1;

    system.setPropagationInterfaces(nullptr, nullptr);
    auto follow = [&](const void* object) {
        LyN::Sound::PlayParams params;
        params.positioned = true;

        const LyN::Sound::System::InstanceId id = system.play(key, u32(LyN::Sound::SlibType::Set), params);

        if (id) system.followObject(id, object, nullptr, LyN::Sound::Propagation::kNoBone, true);

        return id;
    };

    auto settle = [&](f32 seconds) {
        for (int i = 0; i < int(seconds * kUpdatesPerSecond); i++) system.update(kUpdateStep);
    };

    const f32 grace = system.propagationGrace();

    expect(grace > kGraceSecondsLow && grace < kGraceSecondsHigh, "the config's grace time is 5 s");

    int objects[kObjectSlots];

    {
        // SA-035: a deferred play (SLib's flag 0x20: the kits' player, SND_Play) starts at the next update, so the follow
        // that comes right after it (0x5C82B0 tests the instance's flag 0x80000, which the filter insert's start event
        // sets) joins no keyed probe; a follow of the started instance does
        LyN::Sound::PlayParams params;
        params.positioned = true;
        params.deferred = true;

        const LyN::Sound::System::InstanceId late = system.play(key, u32(LyN::Sound::SlibType::Set), params);

        if (late) {
            system.followObject(late, &objects[kDeferredObject], nullptr, LyN::Sound::Propagation::kNoBone, true);
        }

        expect(late && system.keyedProbeCount() == 0 && !system.probeFollowsKeyed(late),
               "a follow before a deferred play's start joins no keyed probe");
        system.update(kUpdateStep);
        expect(system.keyedProbeCount() == 0 && !system.probeFollowsKeyed(late),
               "...the started instance has its own probe");
        system.followObject(late, &objects[kDeferredObject], nullptr, LyN::Sound::Propagation::kNoBone, true);
        expect(system.keyedProbeCount() == 0,
               "...a follow of the same object changes nothing (0x5C82B0 tests the position object)");
        system.followObject(late, &objects[kOtherObject], nullptr, LyN::Sound::Propagation::kNoBone, true);
        expect(system.keyedProbeCount() == 1 && system.probeFollowsKeyed(late),
               "a follow of the started instance to another object joins its keyed probe");
        system.destroy(late);
        settle(kSettleDeferred);
        expect(system.keyedProbeCount() == 0 && system.keyedGraceCount() == 0,
               "...and it goes with the instance after the grace time");
    }

    const void* sharedObject = &objects[0];
    LyN::Sound::System::InstanceId first = follow(sharedObject);
    LyN::Sound::System::InstanceId second = follow(sharedObject);

    expect(first && second && system.keyedProbeCount() == 1, "two sounds that follow one object share one keyed probe");
    expect(system.probeFollowsKeyed(first) && system.probeFollowsKeyed(second), "...and follow it");
    system.destroy(first);
    settle(kSettleBriefly);
    expect(system.keyedProbeCount() == 1 && system.keyedGraceCount() == 0,
           "one of them going leaves the probe with the other");
    system.destroy(second);
    settle(kSettleBriefly);
    expect(system.keyedProbeCount() == 1 && system.keyedGraceCount() == 1,
           "the last one going puts the probe on the grace list");
    settle(kSettleWithinGrace);
    expect(system.keyedProbeCount() == 1, "...where it stays for the grace time");

    const LyN::Sound::System::InstanceId takenBack = follow(sharedObject);

    expect(takenBack && system.keyedProbeCount() == 1 && system.keyedGraceCount() == 0,
           "a new sound of the object takes it back");
    system.destroy(takenBack);
    settle(kSettleBriefly);
    expect(system.keyedGraceCount() == 1, "...and it waits again");
    settle(kSettlePastGraceTime);
    expect(system.keyedProbeCount() == 0, "the grace time out, the probe is freed");

    // slib::ai vt+0x150 (0xC33640 -> 0x5CD200, the door shake's call): a probe made ahead of any sound
    system.keyedWarm(&objects[kWarmObject], LyN::Sound::Propagation::kNoBone, nullptr);
    expect(system.keyedProbeCount() == 1 && system.keyedGraceCount() == 1,
           "a probe made ahead (vt+0x150) waits on the grace list");
    system.keyedWarm(&objects[kWarmObject], LyN::Sound::Propagation::kNoBone, nullptr);
    expect(system.keyedProbeCount() == 1, "...and asking again for the same object makes no second");

    const LyN::Sound::System::InstanceId warm = follow(&objects[kWarmObject]);

    expect(warm && system.keyedProbeCount() == 1 && system.keyedGraceCount() == 0 && system.probeFollowsKeyed(warm),
           "the first sound that follows the object takes it back");
    system.destroy(warm);
    settle(kSettleBriefly);
    expect(system.keyedGraceCount() == 1, "...and it waits again when the sound goes");
    settle(kSettlePastGraceTime);
    expect(system.keyedProbeCount() == 0, "a probe nothing took is freed when the grace time runs out");

    for (int i = 0; i < kGraceListSize; i++) {
        system.keyedWarm(&objects[kWarmFillFirst + i], LyN::Sound::Propagation::kNoBone, nullptr);
    }

    system.keyedWarm(&objects[kWarmRefused], LyN::Sound::Propagation::kNoBone, nullptr);
    expect(system.keyedProbeCount() == kGraceListSize && system.keyedGraceCount() == kGraceListSize,
           "the grace list takes 10 (0x5CF550): an 11th is refused");
    settle(kSettlePastGraceTime);
    expect(system.keyedProbeCount() == 0, "...and they all go when the time is out");

    // 0x40 objects fill the table; a 65th is refused (its sound keeps its own probe)
    std::vector<LyN::Sound::System::InstanceId> ids;

    for (int i = 0; i < kKeyedProbeTableSize; i++) ids.push_back(follow(&objects[i]));
    expect(system.keyedProbeCount() == kKeyedProbeTableSize, "64 objects, 64 keyed probes");

    const LyN::Sound::System::InstanceId extra = follow(&objects[kRefusedObject]);

    expect(extra && system.keyedProbeCount() == kKeyedProbeTableSize && !system.probeFollowsKeyed(extra),
           "a 65th sound gets no probe while 64 are live (the instance cap, 0x5CFBA0)");
    system.destroy(ids[kReusedProbeSlot]);
    settle(kSettleBriefly);

    const LyN::Sound::System::InstanceId again = follow(&objects[kFreshObject]);

    expect(system.keyedProbeCount() == kKeyedProbeTableSize && system.probeFollowsKeyed(again),
           "a probe on the grace list is freed for a new object");

    // an object's death frees its probes and the sets that followed them go back to their own
    system.objectEvent(LyN::Sound::System::ObjectEvent::Destroyed, &objects[kDyingObject]);
    expect(system.keyedProbeCount() == kKeyedProbeTableSize - 1 && !system.probeFollowsKeyed(ids[kDyingObject]),
           "an object's death frees its keyed probe and its sounds' follow");

    // 0x5CD200 makes room as 0x5CFC50 does: at 0x40 live probes it frees one on the grace list, with none there is no room
    for (int i = kGraceFirst; i < kGraceFirst + kGraceCount; i++) {
        system.destroy(ids[i]);  // five probes to the grace list (the instances are gone)
    }

    settle(kSettleBriefly);
    expect(system.keyedProbeCount() == kKeyedProbeTableSize - 1 && system.keyedGraceCount() == kGraceCount,
           "five probes wait on the grace list");
    system.keyedWarm(&objects[kMakeAheadObject], LyN::Sound::Propagation::kNoBone, nullptr);
    expect(system.keyedProbeCount() == kKeyedProbeTableSize && system.keyedGraceCount() == kGraceCount + 1,
           "a probe made ahead takes the 64th place");
    system.keyedWarm(&objects[kMakeAheadNext], LyN::Sound::Propagation::kNoBone, nullptr);
    expect(system.keyedProbeCount() == kKeyedProbeTableSize && system.keyedGraceCount() == kGraceCount + 1,
           "the next one frees the one with the least time left");

    const LyN::Sound::System::InstanceId held = follow(&objects[kMakeAheadNext]);

    expect(held && system.probeFollowsKeyed(held) && system.keyedGraceCount() == kGraceCount,
           "...and a sound of that object takes it");

    // the instance's vt+0x1C (0x5C8370 -> 0x5D01C0 with no object, 0x5D58A0): a position set ends the follow, the keyed
    // probe is let go of and the sound's own probe runs at the position (the localizers of the sound kits do this); the
    // position the object's follow gives (the instance's +0x9C) leaves it
    const LyN::Sound::System::InstanceId moved = follow(&objects[kMovedObject]);
    const LyN::Sound::System::InstanceId carried = follow(&objects[kCarriedObject]);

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
    const LyN::Sound::Propagation::Config& config = propagation.config();

    std::printf(
        "config: perceived angle %.3f distance %.3f, follow every %.2f s for %.2f s within %.1f degrees, height %.3f\n",
        config.perceivedAngle, config.perceivedDistance, config.followInterval, config.followTime, config.followAngle,
        config.listenerHeight);

    const f32 pi = 3.14159265f;

    // The point heard 10 m east, the path pointing north: it turns towards it by (1 - angle share) of 90 degrees
    {
        Gear::Vec3 perceived{kPerceivedDistance, 0, 0};

        propagation.perceive(perceived, {0, 10, 0}, {10, 0, kSourceHeight}, {0, 0, 0});

        const f32 angle = std::atan2(perceived.y, perceived.x) * 180.0f / pi;
        const f32 wanted = (1.0f - config.perceivedAngle) * 90.0f;

        expect(std::fabs(angle - wanted) < kTolerance,
               "the perceived point turns towards the target by (1 - the angle share) of the angle");
        expect(std::fabs(std::hypot(perceived.x, perceived.y) - 10.0f) < kTolerance,
               "...at the same distance when the target is as far");
        expect(perceived.z == kSourceHeight, "...at the source's height");

        Gear::Vec3 south{kPerceivedDistance, 0, 0};

        propagation.perceive(south, {0, -10, 0}, {10, 0, kSourceHeight}, {0, 0, 0});
        expect(std::fabs(std::atan2(south.y, south.x) * 180.0f / pi + wanted) < kTolerance,
               "...and the other way for a target the other side");

        Gear::Vec3 farTarget{kPerceivedDistance, 0, 0};

        propagation.perceive(farTarget, {0, 20, 0}, {10, 0, kSourceHeight}, {0, 0, 0});

        const f32 scale = ((kSquaredFar - kSquaredNear) * config.perceivedDistance + kSquaredNear) / kSquaredNear;

        expect(std::fabs(std::hypot(farTarget.x, farTarget.y) - 10.0f * scale) < kTolerance,
               "...and its distance changes by the config's share of the change of squared distance");
    }

    // The followers by angle
    auto makeProbe = [&](f32 degrees, f32 distance, u32 result) {
        LyN::Sound::Propagation::Probe probe;
        probe.listener = {0, 0, 0};

        const f32 radians = degrees * pi / 180.0f;

        probe.perceived = {distance * std::cos(radians), distance * std::sin(radians), 0};
        probe.source = probe.perceived;
        probe.result = result;
        probe.state = LyN::Sound::Propagation::kProbeReadPaths;

        return probe;
    };

    std::vector<LyN::Sound::Propagation::Probe*> leaders;
    LyN::Sound::Propagation::Probe firstLeader = makeProbe(0, 10, LyN::Sound::Propagation::kResultFirstPath);
    LyN::Sound::Propagation::Probe nearFollower = makeProbe(10, 14, LyN::Sound::Propagation::kResultSecondPath);
    LyN::Sound::Propagation::Probe farLeader = makeProbe(40, 8, LyN::Sound::Propagation::kResultFirstPath);
    LyN::Sound::Propagation::Probe clearLine = makeProbe(5, 6, LyN::Sound::Propagation::kResultClearLine);
    LyN::Sound::Propagation::Probe blockedPath = makeProbe(2, 9, LyN::Sound::Propagation::kResultBothPaths);

    propagation.join(firstLeader, leaders);
    expect(leaders.size() == 1 && firstLeader.leading && !firstLeader.leader, "a probe with no leader to follow leads");
    propagation.join(nearFollower, leaders);
    expect(nearFollower.leader == &firstLeader && nearFollower.fresh && !nearFollower.leading && leaders.size() == 1,
           "one within 15 degrees of a leader follows it");
    propagation.join(farLeader, leaders);
    expect(!farLeader.leader && farLeader.leading && leaders.size() == 2, "one 40 degrees off leads");
    propagation.join(clearLine, leaders);
    expect(!clearLine.leader && clearLine.leading, "a clear line (result 3) follows none and leads");
    propagation.join(blockedPath, leaders);
    expect(blockedPath.leader == &firstLeader,
           "...but one whose result is a path follows the first leader in range, not the clear one");

    // Following: the leader's direction at the follower's own distance, its result and listener
    firstLeader.listener = {1, 2, 0};
    firstLeader.perceived = {1, 2 + 10, 0};  // due north of its listener
    nearFollower.perceived = {1 + 14, 2, 0};
    nearFollower.source = {20, 5, 0};
    nearFollower.timer = 0;
    propagation.follow(nearFollower, firstLeader, 0.5f);
    expect(nearFollower.leader == &firstLeader && std::fabs(nearFollower.perceived.x - 1) < 1e-4f &&
               std::fabs(nearFollower.perceived.y - (2 + 14)) < 1e-4f,
           "a follower is put on its leader's direction from the leader's listener, at its own distance");
    expect(nearFollower.listener.x == 1 && nearFollower.listener.y == 2 && nearFollower.result == firstLeader.result,
           "...with the leader's listener and result");
    expect(std::fabs(nearFollower.distance - std::hypot(19.0f, 3.0f)) < 1e-4f,
           "...and its distance is its source's from that listener");
    propagation.follow(nearFollower, firstLeader, config.followTime);
    expect(!nearFollower.leader, "after the config's follow time it lets go");
    nearFollower.leader = &firstLeader;
    firstLeader.result = LyN::Sound::Propagation::kResultClearLine;
    propagation.follow(nearFollower, firstLeader, 0.01f);
    expect(!nearFollower.leader, "a leader whose line turned clear lets go of its followers");

    return failures ? 1 : 0;
}

// --selftest-object-events: SLib's object events (0xC31AA0 cases 0xE .. 0x12, 0x5E6C10 ..): a sound that follows an object
// is stopped or held by its set's flags (us_Flags 0x100 / 0x200 / 0x400 for the object's death and apply, 0x800 / 0x1000
// for its sector), and an event for another object leaves it alone
int selfTestObjectEvents(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) failures++;
    };

    using Event = LyN::Sound::System::ObjectEvent;

    // two addresses to stand for objects
    const int object = 0;
    const int other = 0;
    const void* thing = &object;
    const void* another = &other;

    auto start = [&](const char* name, const void* follows) {
        const u32 key = findByName(library, name, ".set");
        LyN::Sound::PlayParams params;
        params.positioned = true;

        const LyN::Sound::System::InstanceId id = key ? system.play(key, u32(LyN::Sound::SlibType::Set), params) : 0;

        if (id) system.trackObject(id, follows);
        for (int i = 0; i < 3; i++) system.update(kUpdateStep);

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
    expect((system.instancePauseFlags(id) & kPauseSectorOff) != 0, "its sector going inactive (0x11) holds it (0x400)");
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

    for (Event event : {Event::Deactivated, Event::SectorInactive, Event::Destroyed}) {
        system.objectEvent(event, thing);
    }

    expect(id && system.instancePauseFlags(id) == 0 && !stopped(id),
           "a set without the flags is neither held nor stopped");

    return failures ? 1 : 0;
}

// --selftest-mic-angle: the sets' insert type 27 (0x5F6450): a zombie voice heard from the front, the side and behind the
// listener at one distance gets the micro's angle curves (Curves_Mic_Vol: 0 dB in front, -12 dB behind, Curves_Mic_Filt:
// 20 kHz in front, 5 kHz behind) on top of its distance law; a set without the insert does not
int selfTestMicAngle(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) failures++;
    };

    // The first shipped set with the insert and a 3D volume (a Zmb_ voice), and one with a 3D volume but no insert
    u32 withKey = 0;
    u32 withoutKey = 0;
    u32 withCount = 0;
    std::vector<u32> candidates;

    for (const auto& archive : library.archives()) {
        for (const LyN::BigFile::Entry& entry : archive->entries()) {
            if (entry.name.size() < kSetSuffixLength ||
                entry.name.substr(entry.name.size() - kSetSuffixLength) != ".set")
                continue;

            const auto set = system.set(entry.key);

            if (!set || !set->insert(LyN::Sound::Insert::kVolume3d)) continue;

            if (set->insert(LyN::Sound::Insert::kMicAngle)) {
                withCount++;

                // (a set with a propagation probe is silent until its probe has a result, which this tool has no
                // physics world to give)
                const LyN::Sound::Insert* filter = set->insert(LyN::Sound::Insert::kFilter);
                const bool probed = filter && (filter->insertFlag & LyN::Sound::Insert::kFilterPropagation);

                if (!probed && entry.name.rfind("Zmb_", 0) == 0) candidates.push_back(entry.key);
            } else if (!withoutKey && entry.name.rfind("Wea_", 0) == 0) {
                withoutKey = entry.key;
            }
        }
    }

    expect(!candidates.empty() && withoutKey && withCount > kMinSetsWithInsert,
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

    const Place places[kPlaceCount] = {{"front", 0, {0, kPlaceDistance, 0}},
                                       {"side", 90, {kPlaceDistance, 0, 0}},
                                       {"behind", 180, {0, -kPlaceDistance, 0}}};

    auto hear = [&](u32 key, Gear::Vec3 at, i32& level, u32& cutoff) {
        LyN::Sound::PlayParams params;
        params.positioned = true;
        params.position = at;

        const LyN::Sound::System::InstanceId id = system.play(key, u32(LyN::Sound::SlibType::Set), params);

        for (int frame = 0; frame < kHearFrames; frame++)
            system.update(kUpdateStep);  // (a voice starts after its delay)

        level = kNoLevel;
        cutoff = kOpenCutoffHz;

        for (const auto& voice : system.voices(id)) {
            if (!voice.snapshot) {
                level = std::max(level, voice.level);
                cutoff = std::min(cutoff, voice.lowpass);
            }
        }

        system.destroy(id);

        return id != 0;
    };

    // The first candidate that is audible 5 m in front (the loops and one-shots of the flies, steps and cloth)
    for (u32 key : candidates) {
        i32 heardLevel;
        u32 heardCutoff;

        if (hear(key, places[0].at, heardLevel, heardCutoff) && heardLevel > kAudibleLevel) {
            withKey = key;
            break;
        }
    }

    std::printf("  zombie set %s, weapon set %s, %u sets with the insert\n", library.nameOf(withKey).c_str(),
                library.nameOf(withoutKey).c_str(), withCount);
    expect(withKey != 0, "a zombie set with the insert is audible");
    if (!withKey) return 1;

    i32 level[2][kPlaceCount];
    u32 cutoff[2][kPlaceCount];

    for (int k = 0; k < kPlaceCount; k++) {
        expect(hear(withKey, places[k].at, level[kZombieVoice][k], cutoff[kZombieVoice][k]), "the zombie voice plays");
        expect(hear(withoutKey, places[k].at, level[kWeaponSound][k], cutoff[kWeaponSound][k]),
               "the weapon sound plays");
    }

    for (int k = 0; k < kPlaceCount; k++) {
        std::printf("  %s: zombie voice %d mB %u Hz, weapon %d mB %u Hz\n", places[k].name, level[kZombieVoice][k],
                    cutoff[kZombieVoice][k], level[kWeaponSound][k], cutoff[kWeaponSound][k]);
    }

    for (int k = 1; k < kPlaceCount; k++) {
        const f32 x = std::clamp(places[k].angle, volume->minX, volume->maxX);
        const i32 wantLevel = LyN::Sound::roundAway(volume->evaluate(x) * kMillibelPerDecibel);
        const i32 gotLevel = level[kZombieVoice][k] - level[kZombieVoice][0];

        std::printf("  %s: level %+d mB against the front (the curve says %+d), cutoff %u Hz (front %u)\n",
                    places[k].name, gotLevel, wantLevel, cutoff[kZombieVoice][k], cutoff[kZombieVoice][0]);
        expect(std::abs(gotLevel - wantLevel) <= kLevelToleranceMb, "the level moves by the volume curve's value");

        const u32 wantCut = u32(filter->evaluate(std::clamp(places[k].angle, filter->minX, filter->maxX)));

        expect(cutoff[kZombieVoice][k] <= wantCut + 1, "the cutoff is at most the filter curve's value");
        expect(std::abs(level[kWeaponSound][k] - level[kWeaponSound][0]) <= kLevelToleranceMb,
               "a set without the insert is not moved by the angle");
    }

    expect(level[kZombieVoice][2] - level[kZombieVoice][0] <= kBehindDropMb,
           "behind the listener the voice is at least 10 dB down");
    expect(cutoff[kZombieVoice][2] <= kBehindCutoffHz && cutoff[kZombieVoice][0] > kBehindCutoffHz,
           "behind it is low-passed to 5 kHz, in front it is not");

    return failures ? 1 : 0;
}

// --selftest-mix-state: the group counts the sound kits' mode 7 reads (0x5C8A20 counts an updated set instance on its
// bus, 0x5DF210 adds a group's count to every group above it and commits them) and the custom limit's registry
// (0x6E1690: the play count plus what the kit registered before, against the limit)
int selfTestMixState(const LyN::BigFile::Library& library, LyN::Sound::System& system) {
    int failures = 0;
    auto expect = [&](bool ok, const char* what) {
        std::printf("%s %s\n", ok ? "ok  " : "FAIL", what);
        if (!ok) failures++;
    };

    const u32 line = findByName(library, "VO_ACT3_M15_FD_11_DRKNI_LOG_0007511", ".set");  // a dialogue line, bus 35
    const auto set = system.set(line);

    expect(line && set && set->group == kBusDialogWithDucking, "the test line is on bus 35 (DIALOG_WITH_DUCKING)");
    expect(!system.groupActive(kBusDialogWithDucking) && !system.groupActive(kBusDialogs),
           "no group is active before a sound plays");

    const LyN::Sound::System::InstanceId id = system.play(line, u32(LyN::Sound::SlibType::Set));

    expect(id != 0, "the line plays");
    expect(!system.groupActive(kBusDialogWithDucking), "the count is committed by the update, not by the play");
    system.update(kUpdateStep);
    expect(system.groupActive(kBusDialogWithDucking), "after an update the line's bus is active");
    expect(system.groupActive(kBusDialogs), "and the DIALOGS bus above it");
    expect(!system.groupActive(kBusDialogNoDucking), "not DIALOG_NO_DUCKING beside it");
    system.destroy(id);
    system.update(kUpdateStep);
    expect(!system.groupActive(kBusDialogWithDucking) && !system.groupActive(kBusDialogs),
           "after the line ends the next update clears them");
    expect(!system.groupActive(kGroupPastRange) && !system.groupActive(0xFFFFFFFFu), "a group past 63 is never active");

    // The signal insert's end (event 5, 0x5F6DA0, sent by the set instance's release 0x5C83C0): a set with a signal
    // insert raises its signal while it plays and drops it as the instance is destroyed, not at the next update
    const u32 shot = findByName(library, "Wea_ShotGun_Shoot_Gen", ".set");
    const auto shotSet = system.set(shot);

    expect(shot && shotSet && shotSet->insert(LyN::Sound::Insert::kSignal),
           "the shotgun's shot set carries a signal insert");

    const LyN::Sound::System::InstanceId signalId = system.play(shot, u32(LyN::Sound::SlibType::Set));

    expect(signalId != 0 && system.signalTest(kAllTracks, 0), "while it plays its signal is raised");
    system.destroy(signalId);
    expect(!system.signalTest(kAllTracks, 0), "the destroy drops the signal at once (0x5C72B0 releases the set first)");
    system.update(kUpdateStep);

    // The custom limit: a kit that has played once (count 1) against a limit of 1: the first test adds nothing yet
    // registered, the next ones add its count again (the registry is the cumulative total)
    expect(system.customLimitHolds(kKitWithLimit, 0, kCustomLimit), "custom limit: count 0 holds (total 0)");
    expect(system.customLimitHolds(kKitWithLimit, 1, kCustomLimit), "custom limit: count 1 holds (total 1)");
    expect(!system.customLimitHolds(kKitWithLimit, 1, kCustomLimit),
           "custom limit: the same count again does not (total 2 > 1)");
    expect(system.customLimitHolds(kOtherKit, 1, kCustomLimit), "custom limit: another kit's total starts again");

    return failures ? 1 : 0;
}

int selfTestChain() {
    int failures = 0;

    for (const u32 piece : {1u, 7u, 1000u}) {
        LyN::Sound::ChainSource chain(1, kChainSampleRate);

        chain.push(std::make_shared<RampSource>(kFirstRampStart, kFirstRampLength), 0);
        chain.pushSilence(kSilenceLength, 1);
        chain.push(std::make_shared<RampSource>(kSecondRampStart, kSecondRampLength), 1);
        chain.push(std::make_shared<RampSource>(kThirdRampStart, kThirdRampLength), 2);

        std::vector<i16> all;
        std::vector<i16> block(piece);
        u32 earlyEnd = 0;

        for (int guard = 0; guard < kReadGuard; guard++) {
            if (chain.ended()) earlyEnd++;

            const u32 count = chain.read(block.data(), piece);

            all.insert(all.end(), block.begin(), block.begin() + count);
            if (count == 0) break;
        }

        // before it is sealed the queue only starves; once sealed it ends
        const bool unsealedEnded = chain.ended();

        chain.seal();

        std::vector<i16> expect;

        for (i16 i = kFirstRampStart; i < kFirstRampStart + i16(kFirstRampLength); i++) expect.push_back(i);
        for (u32 i = 0; i < kSilenceLength; i++) expect.push_back(0);
        for (i16 i = kSecondRampStart; i < kSecondRampStart + i16(kSecondRampLength); i++) expect.push_back(i);
        for (i16 i = kThirdRampStart; i < kThirdRampStart + i16(kThirdRampLength); i++) expect.push_back(i);

        const bool same = all == expect;
        const bool ends = chain.ended();

        std::printf(
            "chain read in %u-frame pieces: %zu frames, gapless %s, ends when sealed %s, never ended early %s\n", piece,
            all.size(), same ? "yes" : "NO", ends ? "yes" : "NO", !unsealedEnded && earlyEnd == 0 ? "yes" : "NO");
        failures += !same || !ends || unsealedEnded || earlyEnd != 0;
    }

    // a flush keeps the segment playing and drops what's queued; a cut drops that too
    {
        LyN::Sound::ChainSource chain(1, kChainSampleRate);

        chain.push(std::make_shared<RampSource>(0, 100), kSlotFirst);
        chain.push(std::make_shared<RampSource>(500, 100), kSlotSecond);

        std::vector<i16> block(40);

        chain.read(block.data(), 40);

        const bool playingSlot = chain.playingSlot() == kSlotFirst && chain.queued() == 1;

        chain.flush();
        chain.push(std::make_shared<RampSource>(900, 10), kSlotAfterFlush);
        chain.seal();

        std::vector<i16> rest(200);
        const u32 flushedCount = chain.read(rest.data(), 200);
        const bool flushed =
            flushedCount == 70 && rest[0] == 40 && rest[59] == 99 && rest[60] == 900 && rest[69] == 909;
        LyN::Sound::ChainSource cut(1, kChainSampleRate);

        cut.push(std::make_shared<RampSource>(0, 100), kSlotFirst);
        cut.read(block.data(), 40);
        cut.cut();
        cut.push(std::make_shared<RampSource>(700, 3), kSlotAfterCut);
        cut.seal();

        std::vector<i16> after(10);
        const u32 cutCount = cut.read(after.data(), 10);
        const bool cutOk = cutCount == 3 && after[0] == 700 && cut.ended();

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
