#pragma once

#include <array>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "BigFile/Archive.h"
#include "Gear/Math/Math.h"
#include "K3D/Curve.h"
#include "Objects/ObjectModifier.h"
#include "Sound/SLib/Mixer/AuxBus.h"
#include "Sound/SLib/Mixer/Mix.h"
#include "Sound/SLib/Mixer/Positioning.h"
#include "Sound/SLib/Mixer/SLibMixer.h"
#include "Sound/SLib/Resources/ChainSource.h"
#include "Sound/SLib/Resources/Set.h"
#include "Sound/SLib/Resources/Smx.h"
#include "Sound/SLib/Resources/Wave.h"
#include "Sound/SLib/SLibStream.h"
#include "Sound/SLib/System/Micro.h"
#include "Sound/SLib/System/Propagation.h"
#include "Sound/SnkKit.h"

// SLibSystem (header): the sound engine's front door, LyN's SLib. It holds Config (the project's SND_* settings read
// from default.cfg), Listener (the micro), PlayParams (how a caller plays a resource), System (the engine itself: the
// resource caches, the playing instances, the mixer, the world pause, the switch variables, the propagation probes),
// InstanceList and ItemPlayer (the gamecode's per-object sound helper) and modifierOwner (a sound modifier as the
// switch owner of its instances). The member functions are in SLibSystem.cpp, SLibSystemPlay.cpp, SLibSystemPause.cpp,
// SLibSystemUsers.cpp, SLibSystemUpdate.cpp and SLibSystemProbes.cpp; the instances' own types are in SystemState.h.
// Was: system.h (Config, Listener, PlayParams, System, InstanceList, ItemPlayer) and modifier_owner.h (modifierOwner),
// folded together in wave 5 (docs/after-finishing/target-structure.csv).
// Specified by docs/sound_audit/gaps.md (SA-020, SA-023), docs/deviations.md (T176, T311) and the comments below.

namespace LyN::Sound {

// The numbers behind the defaults and the fixed sizes of this header, named once. The prefix keeps them apart from the
// constants the sources keep to themselves.
constexpr u32 kSystemPauseLevelCount = 3;         // the world pause's levels (SLib's +0x50[l], +0x50[l + 3])
constexpr u32 kSystemGameParamCount = 32;         // the global game parameters 0..31 (0xD9C794 + source * 4)
constexpr u32 kSystemMicCurveCount = 4;           // micro 0's type 1 insert: vol / filter by angle, distance
constexpr u32 kSystemBoneWholeObject = 0xFF;      // the bone that means the object itself (0x5CD8E0)
constexpr u32 kSystemFilterOpenHz = 20000;        // a low-pass cutoff that filters nothing
constexpr u32 kSystemReverbAuxSlot = 0;           // aux slot 0: the room reverb
constexpr u32 kSystemEchoAuxSlot = 1;             // aux slot 1: the echo
constexpr f32 kSystemFirstFrameTime = 1.0f / 60;  // SLib's frame time before its first update

// The exe's default of each SND_* key that default.cfg lacks (0x5D0C70), for the keys of Config that have one
constexpr Millibel kConfigEmulationThreshold = -9000;  // SND_EmulationThreshold (mB)
constexpr u32 kConfigUrgentFadeOutFrames = 4;          // SND_UrgentFadeOutFrames
constexpr u32 kConfigPolyphonyThreshold = 96;          // SND_PolyphonyThreshold[PC] (0x5D18B0)
constexpr u32 kConfigMaxStreams = 8;                   // SND_MaxStream[PC] (0x5C2AE0)
constexpr u32 kConfigMemorySizeTotal = 0xA00000;       // SND_MemorySize[Total][PC] (0x5C2A90), 10 MiB
constexpr u32 kConfigMemorySizePrefetch = 0x400000;    // SND_MemorySize[Prefetch][PC], 4 MiB
constexpr f32 kConfigMicAccMax = 10.0f;                // SND_MicAccMax (0x5E0880)
constexpr u32 kConfigOcclusionInitFreq = 800;          // SND_OcclusionInitFreq (Hz)
constexpr u32 kConfigOcclusionInitUpdatePeriod = 20;   // SND_OcclusionInitUpdatePeriod (calls)

// The sound engine: LyN's SLib (DAT_00D9B7A4, 0x1878 bytes, created by 0x5C0700). It owns the
// sound resources, the playing instances and the mixer. Callers play a resource by key (the
// SLib vtable +4 path, used by SND_Play, the SNK and SNF components), move it, and stop it;
// update() runs once per frame and turns every instance's state into voice gains.
//
// The gamecode's side (slib::ai, vtable 0xD20FB0, and the SND_* script functions) maps onto:
//   SND_Play (1538)                 playKitItem
//   slib::ai +0xEC / +0x64          bank(...)->items[i], play
//   SND_InstanceIsPlaying (1517)    playing
//   SND_InstanceStop (1528)         stop
//   SND_InstanceParamSet (1522)     setParam (slib::ai +0x88, 0xC32B90)
//   slib::ai +0x4C (0xC32510)       setSwitch
//   slib::ai +0x90                  setPosition each frame (InstanceOwnerSet makes SLib follow
//                                   the object; here the caller moves the instance)
// The project config (default.cfg, tag CFG_, text; every SND_* key 0x5D0C70 reads, with the exe's default for a key the
// file lacks; the engine copies it into SLib's fields at 0x5C0990). The numbers are integers in the file: the ones the
// exe scales read as hundredths. Keys of the file the exe never reads (SND_EmulationTime, SND_XtraReroute[...],
// SND_DefaultScp) are not here; docs/sound_audit/gaps.md SA-023 lists what each key does.
struct Config {
    u32 sceneMix = 0;  // SND_SceneMix: _Smx_Config.smx
    u32 propagationConfig = 0;  // SND_PropagationConfigFile: Default_Propagation.spo
    u32 variables = 0;  // SND_SoundVariablesFile: Variables_SWITCH.sva
    u32 categories = 0;  // SND_Category: Categories.sca
    u32 microConfig = 0;  // SND_MicroConfig: _Mic_Config.mic

    // SND_EmulationThreshold (SLib +0x38): the exe's default without the key
    Millibel emulationThreshold = kConfigEmulationThreshold;

    // SND_VirtualizationTime (SLib +0x34, hundredths in the file, 1 s without the key): how long a set stays below the
    // threshold before it is emulated (0x5C8CC0)
    f32 virtualizationTime = 1.0f;

    // SND_ProjectOptions (SLib +0x4C): bit 0 turns the emulation on, bit 0x80 the clustering (0x5C0990); the file has 1
    u32 projectOptions = 0;

    // SND_UrgentFadeOutFrames (SLib +0x3C): a set stolen by the playing limits fades out over 2^n updates (0x5C8500), 4
    // without the key, 0: it is cut. The file has 2
    u32 urgentFadeOutFrames = kConfigUrgentFadeOutFrames;

    // SND_PolyphonyThreshold[PC] (SLib +0x1820 object's +4): the channels of waves the platform voices can hold at once
    // (0x5D18B0); 96 without the key, the file has 90
    u32 polyphonyThreshold = kConfigPolyphonyThreshold;

    // SND_MaxStream[PC] (SLib +0x17F8, 0x5C2AE0): 8 without the key, the file has 10
    u32 maxStreams = kConfigMaxStreams;

    u32 memorySizeTotal = kConfigMemorySizeTotal;  // SND_MemorySize[Total][PC] (0x5C2A90)
    u32 memorySizePrefetch = kConfigMemorySizePrefetch;  // SND_MemorySize[Prefetch][PC]
    f32 rolloff = 1.0f;  // SND_Rolloff (hundredths; SLib +0x24)
    f32 doppler = 1.0f;  // SND_Doppler (hundredths; SLib +0x28, 0x5F44E0)
    f32 surround = 1.0f;  // SND_Surround (hundredths; SLib +0x2C)
    f32 micAccMax = kConfigMicAccMax;  // SND_MicAccMax (hundredths; SLib +0x30, 0x5E0880)

    // SND_OcclusionInitFreq (the SNF manager's +0x1C, clamped to 50..20000 by 0x6DE7F0) and
    // SND_OcclusionInitUpdatePeriod (its +0x20, 20 without the key): the closed bind's cutoff, and how many calls a
    // source keeps the area it was found in
    u32 occlusionInitFreq = kConfigOcclusionInitFreq;
    u32 occlusionInitUpdatePeriod = kConfigOcclusionInitUpdatePeriod;

    f32 filterResonanceFactor = 1.0f;  // SND_FilterResonanceFactor (hundredths), clamped to 0.7..10

    // SND_AutoSwitchCurveKey: the curve of the output speakers 2..5 (0x5C4E60)
    u32 autoSwitchCurveKey = 0;

    // SND_FadeInCurve[Pauselevel<l>] / SND_FadeOutCurve[Pauselevel<l>] (0x5D0C70: the config's +0xC..
    // +0x14 and +0x18..+0x20): the world pause's fades, SLib's +0x50[l] and +0x50[l + 3]
    u32 pauseFadeIn[kSystemPauseLevelCount] = {};
    u32 pauseFadeOut[kSystemPauseLevelCount] = {};
};

Config parseConfig(const std::string& text);

// A "micro" (the listener). On PC one micro follows the camera.
struct Listener {
    Gear::Vec3 position;
    Gear::Vec3 forward{1, 0, 0};
    Gear::Vec3 up{0, 0, 1};
};

// Whose switch values an instance reads (the instance's +0x14C). In the exe it's the sound
// kit component that played it: SND_Play passes the kit, and the gamecode sets a kit's switch
// with slib::ai +0x4C(kit, variable, value). Any stable non-zero id per kit will do (e.g. the
// kit's key and its object's). 0 is what the gamecode passes for global variables.
using Owner = u64;

struct PlayParams {
    bool positioned = false;  // has a world position (3D sets attenuate and pan from it)
    Gear::Vec3 position;
    Gear::Vec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};  // emitter rotation rows, for box falloff
    Millibel volume = 0;  // an extra volume (the instance's +0x24), e.g. SNF door weights
    Owner owner = 0;  // switch owner (+0x14C)

    // SLib's play flag 0x20 (0x5C3860): the start request (0x5D5560(1)) isn't run by the play
    // (0x5D5500) but by the next update's (0x5C24E0), once the instance's start delay is over
    // (startDelaySet). The music's instances (Sound/SnlModifier.h, the SNL's flags 0x22)
    bool deferred = false;
};

class System {
public:
    using InstanceId = u32;  // 0 = none

    // dataDir holds SoundHeaders.bin. background = false renders offline: the caller pulls
    // audio with render(), which also does the streaming work.
    System(const LyN::BigFile::Library& library, const std::filesystem::path& dataDir, bool background = true);
    ~System();

    const LyN::BigFile::Library& library() const { return lib_; }
    Mixer& mixer() { return mixer_; }
    const SceneMix& sceneMix() const { return sceneMix_; }
    const SceneMix::ReverbPreset& reverbPreset() const { return reverbBus_.preset(); }
    const SceneMix::ReverbPreset& echoPreset() const { return echoBus_.preset(); }
    SceneMix::Group::AuxSend reverbSend(u32 group) const { return reverbBus_.groupSend(sceneMix_, group); }
    const Config& config() const { return config_; }
    const MicroConfig& microConfig() const { return microConfig_; }  // _Mic_Config.mic

    // slib::ai vt+0x154 (0xC32380): whether a signal is raised on the tracks of the mask (signal_tracks.h)
    bool signalTest(u32 trackMask, u32 id) const { return signals_.test(trackMask, id); }
    const SwitchVariables& switchVariables() const { return variables_; }

    // Resources, cached by key; nullptr if missing or unreadable (logged once).
    std::shared_ptr<const SoundSet> set(u32 key);  // with its parents' fields inherited
    std::shared_ptr<const MultiPlayer> multiPlayer(u32 key);
    std::shared_ptr<const Bank> bank(u32 key);
    std::shared_ptr<const SceneMix> sceneMixResource(u32 key);
    std::shared_ptr<const LyN::K3D::Curve> curve(u32 key);
    const WaveFormat* waveFormat(u32 key);

    // Starts a set, multi-player, scene-mix snapshot or wave (`type` is its SLib type). 0 if
    // nothing can play (a missing key, an empty slot, a switch value without a child).
    InstanceId play(u32 key, u32 type, const PlayParams& params = {});

    // A bank item by index (slib::ai +0xEC then +0x64). Empty items play nothing.
    InstanceId playBankItem(u32 bankKey, u32 item, const PlayParams& params = {});

    // SND_Play(kit, item, owner, flags) (0x811E80 -> 0x812720): item `item` of the kit's bank
    // `bankIndex` (snk::Interface +0x10; SND_Play uses 0). params.owner is the switch owner
    // the kit's switch values were set with; the position is the kit's object's.
    InstanceId playKitItem(const SoundKit& kit, u32 item, const PlayParams& params, u32 bankIndex = 0);

    // A hole (SLib_hole, type 4; SLib's own, DAT_00D9B79C, made by 0x5C0E40 through SLib
    // vt+0x18(4)): an instance that plays nothing (0x5DB6E0, vtable 0xC8C750) for `duration`
    // seconds, its time counted by the frame time (0x5DB840), or until it's stopped with `loop`
    // (play flag 1: the instance's +0xC). The music's entries without a sound play one
    // (Sound/SnlModifier.h)
    InstanceId playHole(f32 duration, bool loop, const PlayParams& params = {});

    // SND_InstanceStop and the others' stop (0x5D5560(2)): a request. The instance plays on until its turn in the next
    // update (0x5C24E0 runs the request after the instance's own step, 0x5D5500), when it stops with the set's
    // fade-out insert if it has one; a deferred start still waiting is replaced by it (and its delay dropped)
    void stop(InstanceId id);

    // SLib vt+8 (0x5C1C20: the instance's callback dropped, its vt+0x64, 0x5C72B0 for a set): the
    // instance destroyed at once, without its fade-out (its voices cut with the mixer's ramp, its
    // snapshots ended)
    void destroy(InstanceId id);

    // 0x5D5820: the instance's start delay (+0xD0 = the clock + seconds); a deferred instance
    // (PlayParams::deferred) starts at the first update its delay is over at (0x5C24E0). Within
    // 1e-7 of 0 it's dropped: the start goes ahead at the next update. A started instance isn't
    // started again. [I] SLib's clock is the wall clock (0x462670, QueryPerformanceCounter); the
    // updates' dt counts it down here (docs/deviations.md T176)
    void startDelaySet(InstanceId id, f32 seconds);

    // The instance's +0x24 for this update: SLib's commit (0x5D5390, each update) adds it to the
    // volume and clears it, so a caller adds it every frame (the music's fades, SNL::UpdateVolume)
    void volumeAdd(InstanceId id, Millibel volume);

    // +0x128: the volume the last update committed (0x5D5390: +0x1C + +0x24) for its first set: the
    // set's volume with its random part, the user inserts' and the callers' additions (volumeAdd,
    // PlayParams::volume); 0 for none
    Millibel committedVolume(InstanceId id) const;

    // SLib +0x1834: the time between its last two updates (0x5C1EC0), which the music's fades
    // advance by. [I] SLib's is the wall clock's (QueryPerformanceCounter, 1/60 s on the first
    // update); here the last update's dt (docs/deviations.md T176)
    f32 frameTime() const { return dt_; }

    // SLib +0x1834: the wall-clock time between its last two updates (0x5C1EC0), which the music's fades advance by
    // (0x777FC0, 0x778xxx) and an instance's start delay counts down by (0x5D5820 against 0x462670)
    f32 wallTime() const { return wallDt_; }

    // The world's pause (WOR_PauseApply's 0x601720 / 0x6021F0 -> DAT_00D9CCAC vt+0x2C, 0xC31AA0): code
    // 0 / 2 pauses SLib's level 0 / 1 (0x5C4070: the instances fade out over the level's fade-out
    // curve, then are held, 0x5C4440; those started meanwhile start held, 0x5C3860), 1 / 3 resumes it
    // (0x5C4230: released, fading in over the fade-in curve). An instance whose resource's flags have
    // 0x8 (level 0) or 0x10 (level 1) isn't paused (0x5D6050, 0x5D63E0): the menus' cues
    void worldPause(u32 code);

    // The world's reinit (0x601880 -> 0x5C0D60): the levels' pauses dropped, the held instances
    // released (0x5C3E60), then every instance destroyed (0x5C32E0)
    void worldReinit();

    // SND_InstancePause / Resume (0x5D5470 / 0x5D5930 with flag 0x800): the instance's voices paused
    // and resumed. [I] What else the flag holds (its sequences' delays) isn't traced: they run on
    void pause(InstanceId id);
    void resume(InstanceId id);

    // The object system's events (0xC31AA0 cases 0xE .. 0x12; the engine sends them from its object passes, 0x630A10,
    // 0x6311A0, 0x6CDCF0): a set whose flags (+0xA) ask for it is stopped or held, resumed, when the object its instance
    // follows (`trackObject`: the instance's vt+0x2C) goes away or stops applying
    enum class ObjectEvent : u32 {
        Destroyed = 0xE,  // the object is deleted (OBJ_DestroyRequest, the flush): flag 0x100 stops
        Deactivated = 0xF,  // its apply (control 0x400) went off: flag 0x400 holds, else 0x200 stops
        Activated = 0x10,  // ... and on: flag 0x400 resumes

        // its sector stopped being active (0x630A10 with the flag): 0x1000 holds, else 0x800 stops
        SectorInactive = 0x11,
        SectorActive = 0x12,  // ... and active again: 0x1000 resumes
    };

    void trackObject(InstanceId id, const void* object);
    // Ours (co-op, slib::ai::instanceFalloffSet): the instance's sets without a 3D volume insert take the 3D volume and
    // the pan inserts of the set `setKey` (0 none)
    void falloffSet(InstanceId id, u32 setKey);

    // slib::ai's InstanceOwnerSet and every kit's start (vt+0x2C, 0x5D01C0; the exe joins only an instance already
    // started, T331): the instance's propagation probe follows the keyed probe of (object, bone) when `position`, the
    // one probe all the sounds that follow that object share, kept `keyedGrace` seconds after the last of them goes
    // (system_keyed_probes.cpp, now SLibSystemProbes.cpp). A bone other than 0xFF [I] keeps the instance's own probe.
    // `ref` is the object's handle (GameObject::ref), which gives the probe its position.
    void followObject(InstanceId id, const void* object, OBJRef* ref, u32 bone, bool position);

    // 0x5CD8E0: where an object's bone is (0xFF: the object itself), false and `out` left as it was when it has no such
    // bone. The place an instance that follows an object with a bone is put at each update (SlibAi::update)
    bool objectPoint(OBJRef* ref, u32 bone, Gear::Vec3& out) const;

    // slib::ai vt+0x150 (0x5CD200): the keyed probe of (object, bone) made ahead, held by no sound (on the grace list)
    void keyedWarm(const void* object, u32 bone, OBJRef* ref);

    size_t keyedProbeCount() const { return keyed_.size(); }  // tools
    f32 propagationGrace() const { return propagation_.config().keyedGrace; }  // tools
    const Propagation::Config& propagationConfig() const { return propagation_.config(); }  // tools
    size_t keyedGraceCount() const;
    bool probeFollowsKeyed(InstanceId id) const;  // tools: one of the instance's sets follows a keyed probe

    // tools: SND_InstanceStop (or an object event) has been asked of the instance
    bool stopRequested(InstanceId id) const;
    u32 instancePauseFlags(InstanceId id) const;  // tools: the pause flags (+0x18) of the instance's sets, 0 for none
    void objectEvent(ObjectEvent code, const void* object);

    // slib::ai vt+0x34 (0xC323A0): a resource's duration in seconds, its wave's frames over its rate
    // (the resource's vt+0x14: a wave itself; a set in play mode 7 its language slot, English assumed
    // to be 0 as play's, else its first file that has a wave, 0x5E4E80); 0 without one
    f32 duration(u32 key, u32 type);
    bool playing(InstanceId id) const;  // SND_InstanceIsPlaying: the instance is still alive
    bool pending(InstanceId id) const;  // a deferred play whose start (its update, its delay) has not come yet (tools)

    // The instance's playback clock in seconds (slib::ai vt+0x78 and vt+0x7C, 0xC32E10 / 0xC32F30): how far its wave has
    // been played by the mixer, which advances as the audio is pulled (the platform voice's samples played), not by the
    // game's time. None for an instance that has no clock (a scene mix, a multi-player) or that is gone. The event
    // tracks of type 10 follow it (Events/Tracks/Track.h, SA-020)
    std::optional<f32> playPosition(InstanceId id) const;

    // Whether anything pulls the mixer (render): false when the host found no audio device, so no instance has a clock to
    // follow (the exe makes no voices without its XAudio2 engine)
    void setOutputPresent(bool present) { outputPresent_ = present; }

    // Whether any set instance on a scene-mix group, or on a group below it, was updated in the last update
    // (the exe's per-group counts, committed at +0x2F14 by 0x5DF210 and read by the sound kits' mix-state
    // modes, 0x6E1770 / 0x6E19C0): false for a group past 63
    bool groupActive(u32 group) const { return group < kGroupStates && groupState_[group] != 0; }

    // The sound kits' custom play limit (limit kind 2, 0x6E1690): the emitter's play count plus what the same
    // kit file registered before, in a map for the whole run (DAT_00DAD330, released with the engine,
    // 0x605A50), registered again; true while the kit's play limit is not below that total
    bool customLimitHolds(u32 kitKey, u16 playCount, u16 playLimit);

    // Tools: a positioned instance's position (its localizer's), none for an unpositioned one
    std::optional<Gear::Vec3> positionOf(InstanceId id) const;

    // The live instances that play the resource `key` (SLib's instance +8, its id +4: slib::ai vt+0x14
    // walks its four lists for them)
    std::vector<InstanceId> instances(u32 key) const;
    Owner owner(InstanceId id) const;  // whose switch values it reads (+0x14C), 0 for none (tools)

    // The instance's vt+0x1C (slib::ai's InstancePosSet 0xC32C10, the kits' localizers 0x6E10C0 / 0x6E0D70 / 0x6E0240,
    // the music's 0x5D58A0): its position is set, which ends the instance's following of an object (0x5C8370 lets go of
    // the keyed probe it shares, 0x5D01C0(.., 0, 0), and 0x5D58A0 clears the position object +0x9C): the instance's own
    // probe is at the position from then on
    void setPosition(InstanceId id, Gear::Vec3 position);

    // The position an instance that follows an object has because it follows it (the instance's +0x9C, read by
    // 0x5D6220 whenever the sound is placed): moved with the object, still following it
    void followPosition(InstanceId id, Gear::Vec3 position);

    void setVolume(InstanceId id, Millibel volume);
    void setListener(const Listener& listener) { listener_ = listener; }
    const Listener& listener() const { return listener_; }

    // SNF's 0x6DE130 callback, installed by the active sound world. A zero cutoff means that
    // no field occlusion applies to the source. Only filter inserts with bit 31 ask for it.
    void setOcclusionEvaluator(std::function<u32(Gear::Vec3)> callback) { occlusion_ = std::move(callback); }

    // SLib's propagation object uses the registered physics and navigation interfaces; each
    // positioned instance owns its cutoff probe (0x5CFBA0 / 0x5CF1F0).
    void setPropagationInterfaces(physics::Interface* physics, navigation::Interface* navigation) {
        propagation_.interfaces(physics, navigation);
    }

    // Switch variables (0xC32510 -> 0x5CAD00). A value the variable doesn't list becomes its
    // first value; a global variable (the .sva flag) has one value whatever the owner. A switch
    // multi-player reads the value when it starts (0x5DB050).
    void setSwitch(Owner owner, u32 variable, u32 value);
    u8 switchValue(Owner owner, u32 variable) const;  // 0x5CAEC0: the default until set

    // SND_InstanceParamSet semantics (0xC32B90): ids 0x6E..0x7D set instance parameter 0..15
    // of `id` (user-insert sources 3..18; a multi-player passes them to its children,
    // 0x5DB130), ids 0x96..0xB5 set global parameter 0..31 (sources 0x13..0x32; `id` is
    // ignored). False for other ids.
    static constexpr u32 kInstanceParamId = 0x6E;  // the id of instance parameter 0
    static constexpr u32 kGlobalParamId = 0x96;  // the id of global parameter 0

    bool setParam(InstanceId id, u32 paramId, f32 value);
    void setInstanceParam(InstanceId id, u32 index, f32 value);  // index 0..15
    f32 instanceParam(InstanceId id, u32 index) const;  // tools: 0 for none

    // SND_InstanceInsertActivate (1515; slib::ai +0x84 -> set instance +0x44 0x5C6E50 ->
    // 0x5CB690): the user insert of type 8 + index goes live (from off, moving or held), or
    // off with its stop bits (0x40000 holds curve(minX), 0x80000 parks it). User inserts
    // without the live-on-start flag (143 shipped, flags 0x80xxxx) wait for this.
    void activateInsert(InstanceId id, u32 index, bool on);

    // Global game parameters 0..31 (the table at 0xD9C7E0 = 0xD9C794 + source * 4).
    void setGameParam(u32 index, f32 value) {
        if (index < kSystemGameParamCount) gameParams_[index] = value;
    }

    f32 gameParam(u32 index) const { return index < kSystemGameParamCount ? gameParams_[index] : 0.0f; }

    // Game thread, once per frame: delays, sequences, fades, inserts, snapshots, 3D and bus
    // levels -> voice gains and pitches.
    // `dt` is the engine's frame time (SLib +0x182C: DAT_00D93A64, the frame's dt capped as the game's), which the
    // inserts' time, the pauses' fades and the propagation count by; `wallDt` the wall-clock time since SLib's last
    // update (+0x1834, 0x5C1EC0's QueryPerformanceCounter, 1/60 s on the first), which the music's fades and the
    // instances' start delays count by.
    // A negative `wallDt` is `dt`: the headless runs and the offline renders have no wall clock, so their SLib clock is
    // the engine's (docs/deviations.md T176). The windowed game passes the real time of the frame.
    void update(f32 dt, f32 wallDt = -1.0f);

    // Audio thread (or the offline renderer): interleaved stereo float at outputRate().
    void render(f32* out, u32 frames);
    u32 outputRate() const { return mixer_.outputRate(); }

    // A bus's level: its group's level plus what active snapshots add, summed up to MASTER.
    Millibel busLevel(u32 group) const;
    Millibel busOffset(u32 group) const;  // what snapshots add to that group this frame

    // The level a set's voice takes from its bus (0x5E0190): the bus's, with the registered snapshot's levels
    // left out for the sets it excludes, then the set's per-file levels
    Millibel setBusLevel(u32 group, u32 setKey) const;

    size_t instanceCount() const { return instances_.size(); }

    // Tools: the aux slots as the last update left them (the room reverb on slot 0, the echo on slot 1)
    struct AuxState {
        bool reverbOn = false;
        f32 reverbWet = 0;  // the aux voice's volume (linear)
        f32 reverbDecaySeconds = 0;
        bool echoOn = false;
        f32 echoWet = 0;
    };
    AuxState auxState() const;

    // Tools: the live instances held by the world's pause (a level's flag in their pause flags)
    size_t heldCount() const;
    size_t voiceCount() const { return mixer_.voiceCount(); }
    size_t streamCount() const { return streamer_.activeStreams(); }
    std::string describe(InstanceId id) const;  // "Amb_SafeHouse_Room_Hall.set -312 mB" for logs
    std::vector<InstanceId> liveInstances() const;  // tools: the instances alive, oldest first

    // What an instance plays, for tools: one entry per voice (and per snapshot, wave 0).
    struct VoiceInfo {
        u32 setKey = 0;  // the set (or wave, or scene mix)
        u32 waveKey = 0;
        u32 bus = 0;
        Millibel level = 0;  // the voice's total level last update (set, file, inserts, 3D, bus)
        Millibel userVolume = 0;  // of which the user inserts
        f32 pitch = 1;
        u32 lowpass = kSystemFilterOpenHz;  // the cutoffs last applied (Hz)
        u32 highpass = 0;
        u32 userLowCut = kSystemFilterOpenHz;  // of which the user inserts' low-pass
        bool snapshot = false;
        f32 left = 0;  // the first channel's gain to each speaker
        f32 right = 0;
        f32 wetSend = 0;  // the aux sends (linear gain of the set's and its bus's send)
        f32 echoSend = 0;
        f32 weight = 0;  // snapshot: its weight (1 while on)

        // The propagation probe (tools): its cutoff (+0x1D0, 0 until the first cycle's result), the mute the filter
        // insert holds (+0xC), whether the probe is the keyed probe of an object, and the last ray's ends and result
        bool probed = false;
        bool keyed = false;
        bool blocked = false;
        u32 probeCutoff = 0;
        u32 probeState = 0;
        Millibel probeMute = 0;
        Gear::Vec3 probeListener;
        Gear::Vec3 probeSource;

        // The bus's low-pass insert (a snapshot's group insert type 1): the cutoff before it, its frequency, its weight
        u32 preBusLowpass = kSystemFilterOpenHz;
        u32 busInsertHz = 0;
        f32 busInsertWeight = 0;
    };

    std::vector<VoiceInfo> voices(InstanceId id) const;

private:
    struct Track;
    struct UserState;
    struct SetPlay;
    struct Snapshot;
    struct Instance;
    struct Cursor;  // per-set file selection state (the set resource's +0x34 / +0x3C)
    struct ChainPlan;  // the slots a chain still has to queue (play_modes.cpp)

    struct SwitchEntry {
        u16 variable = 0;
        Owner owner = 0;
        u8 value = 0;
    };

    template <class T, class Parse>
    std::shared_ptr<const T> cached(std::unordered_map<u32, std::shared_ptr<const T>>& cache, u32 key, const char* what,
                                    Parse parse);
    f32 random();  // [0, 1): the engine's shared table of 2048 random floats (DAT_00DB9360, cursor DAT_00DBB360)
    Instance* find(InstanceId id);
    const Instance* find(InstanceId id) const;
    void addSet(Instance& instance, u32 key, int depth);
    void addChild(Instance& instance, u32 key, u32 type, int depth);
    void startSet(SetPlay& setPlay);
    void createSet(Instance& instance, SetPlay& setPlay);  // 0x5C9260: the draws of a set instance's creation
    void panDraw(SetPlay& setPlay, const Insert& pan);  // 0x5F2980
    Cursor& cursor(const SoundSet& set, u32 key);
    void startInstance(Instance& instance);  // 0x5D5500's start: the sets started, a hole playing
    void stopInstance(Instance& instance);  // 0x5D5500's stop (request 2): the sets' stop, with their fade-out inserts
    void registerPropagation(const Instance& instance, SetPlay& setPlay);  // 0x5F5250 event 0 -> 0x5CFBA0

    // The set's insert type 27 (system_micro.cpp, now Micro.cpp, 0x5F6450): the instance's level on the micro and its
    // angle cutoff
    bool microAngle(const SoundSet& set, Gear::Vec3 source, Millibel& level, u32& cutoff) const;

    // The keyed probes (system_keyed_probes.cpp: 0x5CFC50 find or make, 0x5D06E0 let go, 0x5CEE90 free) and the
    // propagation update over the lists (system_propagation.cpp, 0x5CD310)
    struct KeyedProbe {
        const void* object = nullptr;
        u32 bone = kSystemBoneWholeObject;
        OBJRef* ref = nullptr;
        Propagation::Probe probe;
        i32 refs = 0;  // +0x1FC: the sets that follow it
    };

    // The grace list (+0x120): a keyed probe nobody follows goes when its time runs out
    struct GraceEntry {
        const void* object = nullptr;
        u32 bone = kSystemBoneWholeObject;
        f32 time = 0;
    };

    KeyedProbe* keyedFind(const void* object, u32 bone);
    bool keyedGraced(const void* object, u32 bone) const;
    bool graceAdd(const void* object, u32 bone);  // 0x5CF550
    void graceRemove(const void* object, u32 bone);  // 0x5CFF50
    bool keyedAcquire(const void* object, u32 bone, OBJRef* ref);
    bool keyedMakeRoom();
    KeyedProbe& keyedMake(const void* object, u32 bone, OBJRef* ref, i32 refs);
    void keyedRelease(const void* object, u32 bone);
    void keyedFree(const void* object, u32 bone);  // 0x5CEE90

    // 0x5D01C0: the set's probe follows the keyed probe of (object, bone), none: runs its own again
    void keyedFollow(SetPlay& setPlay, const void* object, u32 bone, OBJRef* ref);
    void keyedDestroyObject(const void* object);  // 0x5D00C0
    void probeRelease(SetPlay& setPlay);  // 0x5D0630: the set's probe goes (a keyed one let go of)
    void propagationUpdate(f32 dt);  // 0x5CD310
    void probeSources();  // 0x5D0790
    void probeFollowers();  // 0x5CDCA0
    void probeListRemove(Propagation::Probe* probe, std::vector<Propagation::Probe*>& list);

    // 0x5CFE20: a probe off the list of those that step, its followers freed
    void probeStepsOff(Propagation::Probe* probe);

    // The position a set instance has (+0x3C, 0x5D5CE0): its probe's perceived point once it has one, else the instance's
    Gear::Vec3 soundPosition(const Instance& instance, const SetPlay& setPlay) const;
    bool admitSet(Instance& instance, SetPlay& setPlay);  // 0x5C9030: per-set and category limits

    // 0x5C8500: the set stolen by a limit fades out over 2^SND_UrgentFadeOutFrames updates
    void urgentStop(SetPlay& setPlay);

    // 0x5C8A20's end: the step added to the level, doubled; the set ends at -10000
    void urgentUpdate(SetPlay& setPlay);
    void virtualise(SetPlay& setPlay);  // 0x5C8CC0: a quiet set is emulated, a loud one wakes up

    // 0x5D18B0 / 0x5E7AE0: the channels the platform voices hold (the budget SND_PolyphonyThreshold[PC] caps); a set that is
    // emulated, stolen or over holds none
    u32 voiceChannelsInUse() const;
    bool startTrack(SetPlay& setPlay, u32 slot, bool withDelay);

    // The play modes that play several files one after another (play_modes.cpp): the sequences
    // (5, 6, 9: 0x5E3C50, 0x5E3FE0), the chains (2, 3: 0x5E2250, 0x5E2BC0) and their stops (0x5C85F0)
    i32 drawWeighted(const std::vector<f32>& weights, u32 from, u32 to);  // 0x5CA5E0
    void sequenceStart(SetPlay& setPlay);
    void sequenceFilePlay(SetPlay& setPlay, i32 slot);
    void sequenceAdvance(SetPlay& setPlay);  // its file is over: the next one (0x5E3E60, 0x5E41F0)
    bool sequenceStopNext(SetPlay& setPlay);  // stopped, nothing playing (0x5E3CB0, 0x5E40D0)
    void sequenceStop(SetPlay& setPlay);
    void chainStart(SetPlay& setPlay);
    void chainPlanSorted(SetPlay& setPlay);
    void chainPlanRandom(SetPlay& setPlay);
    void chainSlotPush(SetPlay& setPlay, u32 slot);
    void chainFeed(SetPlay& setPlay);  // keeps its queue a few segments ahead
    void chainStop(SetPlay& setPlay);
    bool modeStop(SetPlay& setPlay);  // a set instance's stop by its play mode (0x5C85F0)
    Millibel fade(const Instance& instance, const SetPlay& setPlay) const;
    f32 userSource(const Instance& instance, const SetPlay& setPlay, const UserState& userState) const;
    void userEvent(Instance& instance, SetPlay& setPlay, UserState& userState, int event);
    void userApply(SetPlay& setPlay, const UserState& userState);
    void applyDoppler(Instance& instance, SetPlay& setPlay,
                      const Insert& insert);  // 0x5F44E0: the Doppler insert's update
    void applyCone(Instance& instance, SetPlay& setPlay, const Insert& insert);  // 0x5F5AD0: the cone insert's update
    void updateUsers(Instance& instance, SetPlay& setPlay, int event);

    // The signal inserts (type 29): event 4 raises their signals, event 5 (the set's end) lets them go
    void signalsStart(SetPlay& setPlay);
    void signalsEnd(SetPlay& setPlay);
    void commitGroupStates();  // 0x5DF210's tail
    f32 resourcePitchDraw(const Insert& insert);
    void stopSnapshot(Snapshot& snapshot);
    void updateSnapshot(Instance& instance, Snapshot& snapshot, f32 dt);
    void applyGains(Instance& instance);

    // The world pause's levels (0x5C4070 / 0x5C4230 / 0x5C4440 / 0x5C3E60) and an instance's pause
    // flags (+0x18: 0x5D5470 sets, 0x5D5930 clears; its voices held while any is set)
    template <class F>
    void eachPausable(F&& visit);
    void pauseFlagsSet(SetPlay& setPlay, u32 mask);
    void pauseFlagsClear(SetPlay& setPlay, u32 mask);
    void pauseLevel(u32 level);
    void resumeLevel(u32 level);
    void pauseStep(f32 dt);
    Millibel pauseFade(u32 levelBits) const;

    const LyN::BigFile::Library& lib_;
    Config config_;
    SceneMix sceneMix_;
    std::vector<Category> categories_;
    SwitchVariables variables_;
    SoundHeaders headers_;
    Mixer mixer_;
    Streamer streamer_;
    bool background_;
    Listener listener_;
    PanThresholds panThresholds_;
    MicroConfig microConfig_;  // _Mic_Config.mic (0x5EAC20)
    std::vector<std::unique_ptr<KeyedProbe>> keyed_;  // the keyed probes (+0xC0), in the order they were made
    std::vector<GraceEntry> grace_;  // +0x120

    // The propagation object's lists: the probes that step themselves, instance probes and keyed ones in the order they
    // were put there (+0xDC); the instance probes that follow a keyed probe (+0xEC); the leaders (+0xFC). The followers'
    // timer (+0x118) is not initialised in the exe's object that has been read: [I] 0, so it draws at the first update
    std::vector<Propagation::Probe*> probes_;
    std::vector<Propagation::Probe*> followers_;
    std::vector<Propagation::Probe*> leaders_;
    f32 leaderTimer_ = 0;

    // +0xAC: the instance probes live (0x5CD310 does nothing with this and the keyed count at 0)
    size_t instanceProbes_ = 0;

    // micro 0's type 1 insert: vol / filter by angle, then by distance
    std::shared_ptr<const LyN::K3D::Curve> micCurves_[kSystemMicCurveCount];
    Propagation propagation_{Propagation::Config{}};
    std::function<u32(Gear::Vec3)> occlusion_;
    SignalTracks signals_;  // 0xD9C8F0
    std::vector<std::unique_ptr<Instance>> instances_;
    InstanceId nextId_ = 1;
    u64 nextSetOrder_ = 1;
    std::unordered_map<const Insert*, f32> pitchLast_;  // pitch resource +0x18, shared by its instances
    f32 dt_ = kSystemFirstFrameTime;  // SLib's frame time (+0x182C), the last update's
    bool outputPresent_ = true;
    f32 wallDt_ = kSystemFirstFrameTime;  // SLib's wall-clock time between updates (+0x1834)

    // The micro's velocity (0x5E0880): the position's change over the frame time, each component held within
    // SND_MicAccMax x the frame time of the last one. Starts at rest with the last position at the origin.
    Gear::Vec3 micVelocity_;
    Gear::Vec3 micLastPosition_;

    // The scene-mix groups' counts of updated set instances (this update's, and the last committed one that
    // groupActive reads), and the custom play limits of the sound kits
    static constexpr u32 kGroupStates = 64;
    std::array<u16, kGroupStates> groupCounts_{};  // +0x2E94 this update's
    std::array<u16, kGroupStates> groupState_{};  // +0x2F14 committed
    std::unordered_map<u32, u32> customLimits_;  // DAT_00DAD330

    // The world pause: the levels paused (+0x68, 4 << level), and per level its fade (+0x48's bits
    // 0x10000000 << l fading out, 0x1000000 << l fading in), the time on its curve (+0x70) and its
    // level (+0x7C, an integer: round(curve(t) x 100), mB; 0x5D59A0 adds it to each instance's +0x24)
    u32 pausedLevels_ = 0;

    struct PauseLevel {
        int fade = 0;  // 1 fading out, 2 fading in
        f32 t = 0;
        i32 level = 0;  // mB, an integer (CVTTSS2SI stores it, 0x5C4440)
    };

    PauseLevel pauseLevels_[kSystemPauseLevelCount];
    f32 gameParams_[kSystemGameParamCount] = {};
    std::vector<SwitchEntry> switches_;
    std::unordered_map<u32, i64> busOffsets_;  // group id -> mB from snapshots, this frame

    // group id -> mB from the snapshot that holds the excluded-file registry (+0x2014), kept apart
    std::unordered_map<u32, i64> exclusionOffsets_;
    MixDucking mixDucking_;  // the exclusive-ducking sums (+0x70 of each flagged mix)
    MixFiles mixFiles_;  // the per-file levels and the excluded files of this frame
    GroupInserts groupInserts_;  // the pan bounds (type 0) and 3D volume scale (type 2) inserts of this frame
    AuxBus reverbBus_{kSystemReverbAuxSlot};  // aux slot 0: the room reverb
    ReverbSettings lastReverb_;  // what the last update gave the mixer (tools: auxState)
    AuxBus echoBus_{kSystemEchoAuxSlot};  // aux slot 1: the echo

    struct ActiveBusLowpass {
        u32 priority = 0;
        u32 frequency = kSystemFilterOpenHz;
        f32 weight = 0;
    };

    std::unordered_map<u32, ActiveBusLowpass> busLowpasses_;  // group insert type 1 (0x5F56BC)
    std::unordered_map<u32, std::shared_ptr<const SoundSet>> sets_;
    std::unordered_map<u32, std::shared_ptr<const MultiPlayer>> multiPlayers_;
    std::unordered_map<u32, std::shared_ptr<const Bank>> banks_;
    std::unordered_map<u32, std::shared_ptr<const SceneMix>> sceneMixes_;
    std::unordered_map<u32, std::shared_ptr<const LyN::K3D::Curve>> curves_;
    std::unordered_map<u32, WaveFormat> waveFormats_;
    std::unordered_map<u32, std::unique_ptr<Cursor>> cursors_;
    std::unordered_set<u32> failed_;
};

// A gamecode instance list (rabbids: {data, count, capacity, +0x10 item}), and its helpers
// FUN_10039C30 (anything still playing) and FUN_1003A440 (stop what plays, forget the item).
struct InstanceList {
    std::vector<System::InstanceId> ids;
    i32 item = -1;  // the bank item the list holds, -1 none

    // The helper's own list after its init (0x10039B30: first slot -1, item -1): plays through
    // it are fire-and-forget (FUN_1003A1C0 calls SND_Play and keeps nothing).
    bool untracked = false;
};

bool playing(const System& system, const InstanceList& list);
void stop(System& system, InstanceList& list);

// The gamecode's per-object sound helper (HumanPuppetFPS's at puppet +0x148, via actor
// vt+0x98 -> FUN_10274DE0 -> FUN_10039F00 -> FUN_1003A1C0): plays a kit's bank item into an
// instance list.
//  - No restart: when the list holds `item` and something in it still plays, nothing starts
//    and the list's first instance is returned (unless `force`).
//  - A switch value (variable >= 0 and value >= 0) is set on the kit first.
//  - A play resets the list when the helper's flag (+8) is set: what still plays in it is
//    stopped (when it held an item), then the list holds just the new instance and `item`.
//    The flag is set by the helper's init (0x10039B30) and after every play, and cleared by
//    the reset, so in practice every tracked play resets its list.
// The multi-viewport distance filter of FUN_10039F00 (one play per viewport in range) isn't
// reproduced: single player has one viewport and the player's sounds are at the player.
class ItemPlayer {
public:
    explicit ItemPlayer(System& system) : system_(system) {}
    System::InstanceId play(InstanceList& list, const SoundKit& kit, u32 item, const PlayParams& params,
                            i32 switchVariable = -1, i32 switchValue = -1, bool force = false);

private:
    System& system_;
    bool reset_ = true;  // +8
};

// A modifier (a sound kit, the music's) as the switch owner of its instances (SLib's instance +0x14C,
// the owner the switch manager's values are kept for, 0x5CADB0). The exe compares the owner's address
// (0x5CADB0 matches `puVar1[1] == param_3`), which in a long run another object made where a freed
// one had been can come to hold, taking over the freed one's switch values. [I] The host's owner is
// the modifier's identity instead, a number never reused, so a new kit starts at its variables' first
// values and the run's output doesn't ride on the allocator (deviations.md T311). Bit 63 keeps it
// apart from the addresses the other owners (the sound world's emitters, the tools') are.
constexpr u64 kModifierOwnerBit = u64(1) << 63;

inline Owner modifierOwner(const LyN::Objects::Modifier* kit) { return kit ? kModifierOwnerBit | kit->identity() : 0; }

}  // namespace LyN::Sound
