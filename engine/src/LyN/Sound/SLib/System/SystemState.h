#pragma once

#include <algorithm>
#include <array>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "Sound/SLib/Mixer/Mix.h"
#include "Sound/SLib/Resources/ChainSource.h"
#include "Sound/SLib/System/SLibSystem.h"

// The instances snd::System keeps (private to the module: SLibSystem*.cpp and PlayModes.cpp include it).
// A set instance is SetPlay (SLib's 0x5C7980 / 0x5C8A20 object, size 0x2xx), a scene-mix instance is a Snapshot
// (0x5DB9C0), and Instance holds what SLib's play of a resource made: the sets and snapshots of its children,
// flattened. The small types (Cursor, Track, UserState, ChainPlan) are what a set instance keeps for its random
// draws, its voices, its user inserts and its chain's queue.
// The play-mode state machines that use them are in PlayModes.cpp; docs/formats/sound.md specifies the resources.
namespace LyN::Sound {

// The no-repeat random mode's cursor, kept for each set resource (found by its key): where the next play of it starts.
struct System::Cursor {
    u32 current = 0;            // +0x34: the slot the next play uses
    std::vector<f32> weights;   // +0x3C: remaining weights for the no-repeat random mode
    bool drawsCurrent = false;  // the mode flags' top bit (+0x2C): the first instance draws `current`
};

// One platform voice a set instance plays: a file, with what was last applied to it (the tools read the last ones).
struct System::Track {
    // A cutoff of 20000 Hz is a filter that is open: SLib's default for a low-pass (the filter insert's, 0x5F52A0)
    static constexpr u32 kOpenCutoffHz = 20000;

    // The sample rate a file's voice is given before its wave's own is known (0x5C9260 defaults to 48 kHz)
    static constexpr u32 kDefaultSampleRate = 48000;

    Mixer::VoiceId voice = 0;
    u32 slot = 0;
    u32 waveKey = 0;
    Millibel fileVolume = 0;
    u32 channels = 1;
    u32 formatRate = kDefaultSampleRate;  // first wave's decoded sample rate (0x5C9260)
    u32 rate = kDefaultSampleRate;        // +0x128: current voice frequency; 0x5C9260 defaults to 48 kHz

    // the wave's frames (the wave info's +0x64), for a looping voice's position
    u32 frames = 0;
    bool loops = false;  // the file's loop flag (the wave instance's +0xC)
    Millibel level = kSilence;  // last applied total, for tools
    u32 lowpass = kOpenCutoffHz;  // last applied low-pass cutoff, for tools
    u32 highpass = 0;  // last applied high-pass cutoff, for tools
    f32 left = 0;  // source channel 0's gain to the left speaker, for tools
    f32 right = 0;  // source channel 0's gain to the right speaker, for tools
};

// A user insert's runtime state (the insert instance, 0x5CB570; events 0x5CC0D0).
struct System::UserState {
    const Insert* in = nullptr;
    int state = 0;  // +0x08: 0 inactive, 1 live, 2 moving to the goal, 3 held, 4 parked
    f32 x = 0;  // +0x10: the source's value
    f32 s = 0;  // +0x14: smoothed
    f32 y = 0;  // +0x18: the curve's value, what the target gets
};

// The slots a chain plays still (0x5E2250 / 0x5E2BC0 queue them as buffers). `queue` holds them in
// order; when it runs low `refill` (a chain that goes on for ever) adds the next ones.
struct System::ChainPlan {
    std::deque<u32> queue;
    std::function<void(std::deque<u32>&)> refill;
};

// A set instance (SLib's 0x5C7980 / 0x5C8A20 object): the voices it plays, its inserts' state, its probe and every
// timer of its stop, pause and emulation. The parts are grouped by what updates them.
struct System::SetPlay {
    // The most source channels a set's file has (the arrays below hold one entry for each)
    static constexpr size_t kMaxSourceChannels = 8;

    // 0x5F2980 draws two spread values for each source channel (panDraws)
    static constexpr size_t kPanDrawsPerChannel = 2;

    // The aux sends a user insert can set: targets 5..8 (0x5CB710)
    static constexpr size_t kUserSendCount = 4;

    u32 key = 0;
    Propagation::Probe propagation;  // 0x5CFBA0: belongs to the requesting set, including SMP children

    // 0x5F5250 event 0 -> 0x5CFBA0 gave the set a probe (the instance's flag 0x80000); the filter
    // insert instance's +0xC (propagationMb) starts at -10000 and, once the probe has a cutoff, loses
    // two bits a frame (0x5F52A0); it is added to the voice's level register all the while
    bool propagationRegistered = false;

    // The probe is on the propagation object's lists (the instance's flag 0x80000, set by 0x5CFBA0, cleared by
    // 0x5D0630)
    bool probeListed = false;
    Millibel propagationMb = 0;

    // 0x5D5CE0, each update: +0x78 = (position - last position) / frame time, 0 on the first update (flag 0x2000000);
    // +0x6C the last position. The position is the set instance's (+0x3C): the probe's perceived point when it has one.
    Gear::Vec3 velocity;
    Gear::Vec3 lastPosition;
    bool hasLastPosition = false;

    // The bus's low-pass insert (group insert type 1, 0x5F52A0's last step) as last applied, for tools: the cutoff
    // before it, its frequency (0: none on the set's buses) and its snapshot weight
    u32 preBusLowpass = Track::kOpenCutoffHz;
    u32 busInsertHz = 0;
    f32 busInsertWeight = 0;

    // The world pause: the levels whose fade it takes (+4's 4 << l, set by a level's pause, 0x5C4070),
    // its pause flags (+0x18: 4 << l a level's hold, 0x800 SND_InstancePause; it isn't updated while
    // any is set, 0x5C24E0) and the levels it's exempt from (its resource's flags +0xA: 0x8 level 0,
    // 0x10 level 1, as the instance's +4 & 1 / & 0x100000, 0x5D6050)
    u32 levelBits = 0;
    u32 pauseFlags = 0;
    u32 exempt = 0;

    std::shared_ptr<const SoundSet> set;  // null for a bare wave
    Millibel volume = 0;  // mi_Volume + random (the instance's +0x1C)

    std::array<f32, kMaxSourceChannels * kPanDrawsPerChannel> panDraws{};  // 0x5F2980's two spread draws per channel

    u32 sourceChannels = 1;  // +0x124: the channels of the first file with a wave (0x5C9260)
    std::vector<Track> tracks;
    std::vector<UserState> users;  // the set's user inserts
    std::vector<f32> pitchDraws;  // type-1 instances +0xC, in resource insert order
    bool admitted = false;  // 0x5C9030 has accepted this set instance
    bool signalsRaised = false;  // its signal inserts' start (event 4) has run, their end (5) not
    u64 startOrder = 0;  // +0x290 (start time), ordered within one frame
    Millibel userMb = 0;  // this update's user-insert volume (+0x24)

    std::array<Millibel, kMaxSourceChannels> userChannelMb{};  // 0x5CB710 -> 0x5E1B70, mask +8 on a multichannel source

    // Target 3 (0x5E1DF0 / 0x5E1D30): the pan coordinate a user insert sets for every source channel, or (an insert
    // with a channel mask) for the channels of the mask
    std::optional<f32> userPanAll;
    std::array<std::optional<f32>, kMaxSourceChannels> userPanChannel{};

    f32 wetSend = 0;  // the wet aux send applyGains last used (linear, before the voice level)
    f32 echoSend = 0;  // the echo aux send applyGains last used (linear, before the voice level)

    // 0x5CB710 targets 5..8: this update's aux send levels (+0x150..+0x15C)
    std::array<Millibel, kUserSendCount> userSendMb{};

    f32 pitch = 1;  // this update's pitch factor (+0x28, x the base +0x20 = 1)

    // This update's cutoffs from the user inserts (+0x30 the low-pass, +0x34 the high-pass; the
    // filter insert takes the lowest and the highest with its own, 0x5F52A0)
    u32 userLowCut = Track::kOpenCutoffHz;
    u32 userHighCut = 0;

    // Sequences (modes 5, 6, 9) and chains (2, 3): the set instance's own state (PlayModes.cpp)
    bool sequence = false;  // modes 5, 6, 9: a file after another, each its own voice
    i32 seqSlot = -1;  // +0x280: the slot playing (or last), -1 none
    u32 seqCount = 0;  // +0x284: the loop region's loops (5) / files (6) played
    std::vector<f32> seqWeights;  // +0x288: the weights the random modes draw by
    std::vector<f32> seqWeightsHeld;  // +0x28C: mode 3's second copy
    f32 wait = 0;  // sequences: blank time before the next slot

    // The state (+0x29C): 1 the files before the loop region, 2 in it, 3 after it (0 without a loop
    // count); and the instance's stop (state 3, +0x10)
    u16 seqState = 0;
    bool seqStopping = false;
    std::shared_ptr<ChainSource> chain;  // modes 2, 3: the one voice's queue
    bool chainSealed = false;  // nothing more will be queued on it
    ChainPlan plan;  // what's left to queue on it

    // The urgent stop (0x5C8500, SND_UrgentFadeOutFrames): +0x2B8 is the step in mB the set's level register takes
    // each update, doubled after every one (urgentStep), 0 when the set isn't being cut; urgentMb is this update's
    // share. The set stops counting for the playing limits at once (+0x290 cleared) and is destroyed when the
    // register is below -10000
    i32 urgentStep = 0;
    Millibel urgentMb = 0;
    bool urgent = false;

    // The emulation (0x5C8CC0, SND_EmulationThreshold / SND_VirtualizationTime): a set below the threshold for the
    // whole virtualisation time gives up its platform voices (+0x2B0) and takes them back when it is loud enough
    // again. The timer (+0x2B4) is the time left; 0 when it isn't running
    bool emulated = false;
    bool virtualCounting = false;
    f32 virtualTimer = 0;
    bool finished = false;
    bool groupStopping = false;  // the enclosing all-children multi-player stopped it
    f32 groupStopAge = 0;
    f32 groupStopDuration = 0;
};

// A scene-mix instance (0x5DB9C0; update 0x5DBF40, stop 0x5DBED0).
struct System::Snapshot {
    u32 key = 0;
    u32 levelBits = 0;  // as SetPlay's
    u32 pauseFlags = 0;
    u32 exempt = 0;
    std::shared_ptr<const SceneMix> mix;
    int state = 1;  // +0x150: 1 fading in, 2 on, 3 fading out; 0 ended
    f32 t = 0;  // +0x154
    f32 timer = 0;  // +0x164: mf_Time, then a stop
    Millibel fade = 0;  // +0x158 (in) or +0x15C (out)
    f32 weight = 0;  // the linear gain its levels are scaled by
    ParamVolumeState paramVolume;  // +0x168: tag 19's state, made at the start (0x5DC280)

    // +0x14 = 2: the timer asked for the stop (0x5D5560), SLib runs it at the next update
    bool stopRequested = false;
};

// One play of a resource (the object slib::ai's play makes): the set and scene-mix instances of its children and the
// state they share (the object it follows, its age, its stop, its delay, its hole).
struct System::Instance {
    // The bone number that names the whole object, and the "none" of the position bone (0xFF)
    static constexpr u32 kWholeObjectBone = 0xFF;

    // The parameters an instance carries (+0xDC): a multi-player copies them to its children (0x5DAD30)
    static constexpr size_t kInstanceParamCount = 16;

    struct MultiGroup {
        // 0x5DB380 tests the first child and, unless resource flag 0x80 is set,
        // 0x5DB2F0 sends stop state 2 to every child when that first child ends.
        // The ranges are stable because finished set slots stay in this instance.
        size_t firstSetEnd = 0;
        size_t firstSnapshotEnd = 0;
        size_t setBegin = 0;
        size_t snapshotBegin = 0;
        size_t setEnd = 0;
        size_t snapshotEnd = 0;
        bool stopSent = false;
    };

    InstanceId id = 0;
    u32 key = 0;  // the resource it plays (+8)
    u32 type = 0;  // its SLib type (+8's +8): 3 set, 5 scene mix, 7 multi-player, 10 wave
    PlayParams params;
    std::vector<SetPlay> sets;
    std::vector<Snapshot> snapshots;
    std::vector<MultiGroup> multiGroups;

    // +0x84: the object the instance follows (the instance's vt+0x2C, slib::ai's InstanceOwnerSet and every kit's
    // start, 0x6E0D70), which the object system's events name (0xC31AA0's cases 0xE..0x12, SLibSystemProbes.cpp); an
    // opaque handle
    const void* trackedObject = nullptr;

    f32 instanceParams[kInstanceParamCount] = {};  // +0xDC (a multi-player copies them to its children, 0x5DAD30)
    std::shared_ptr<const SoundSet> falloff;  // ours (co-op, falloffSet): the set whose 3D volume and pan stand in

    // +0x9C / +0x90: the object the instance's position follows and its bone (the instance's vt+0x2C, 0x5D5700), none /
    // 0xFF; a position set clears them (0x5D58A0)
    const void* positionObject = nullptr;
    u32 positionBone = kWholeObjectBone;
    f32 age = 0;
    bool stopping = false;
    // The stop request (0x5D5560(2), what the callers' stop makes: +0x14 = 2): the instance's update runs it after its
    // own step (0x5C24E0 -> 0x5D5500), so the instance plays on until then; a deferred start waiting for its turn is
    // replaced by it
    bool stopRequested = false;
    f32 stopAge = 0;
    f32 stopDuration = 0;
    bool ended = false;

    // A deferred play (flag 0x20): its start request (+0x14) waits for an update, and for its delay
    // (+0xD0, startDelaySet)
    bool pending = false;
    // A deferred multi-player's children aren't made yet: its start makes them (0x5DAED0 -> 0x5DB5A0)
    bool childrenPending = false;
    f32 startDelay = 0;
    Millibel frameVolume = 0;  // +0x24 from volumeAdd, this update's
    Millibel committed = 0;  // +0x128, the last update's commit

    // A hole (SLib_hole_instance, 0x5DB6E0): +0x200 its duration, +0x204 its time, +0x208 playing
    // (its start 0x5DB770 sets it, its update 0x5DB840 clears it at the duration without the loop)
    struct Hole {
        bool used = false;
        bool loop = false;
        bool playing = false;
        f32 duration = 0;
        f32 t = 0;
    } hole;

    bool snapshotsAlive() const {
        return std::any_of(snapshots.begin(), snapshots.end(),
                           [](const Snapshot& snapshot) { return snapshot.state != 0; });
    }
};

}  // namespace LyN::Sound
