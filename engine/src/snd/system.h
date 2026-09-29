#pragma once

#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "big/archive.h"
#include "core/math.h"
#include "k3d/curve.h"
#include "snd/mixer.h"
#include "snd/set.h"
#include "snd/smp.h"
#include "snd/smx.h"
#include "snd/stream.h"
#include "snd/wave.h"

// The sound engine: LyN's SLib (DAT_00D9B7A4, 0x1878 bytes, created by 0x5C0700). It owns the
// sound resources, the playing instances and the mixer. Callers play a resource by key (the
// SLib vtable +4 path, used by SND_Play, the SNK and SNF components), move it, and stop it;
// update() runs once per frame and turns every instance's state into voice gains.
namespace snd {

// The project config (default.cfg, tag CFG_, text; SND_* keys read by 0x5D0C70).
struct Config {
    u32 sceneMix = 0;                            // SND_SceneMix: _Smx_Config.smx
    Millibel emulationThreshold = kEmulationThreshold;  // SND_EmulationThreshold
    u32 maxStreams = 10;                         // SND_MaxStream[PC]
    f32 rolloff = 1.0f;                          // SND_Rolloff (absent: 1)
};
Config parseConfig(const std::string& text);

// A "micro" (the listener). On PC one micro follows the camera.
struct Listener {
    core::Vec3 position;
    core::Vec3 forward{1, 0, 0};
    core::Vec3 up{0, 0, 1};
};

struct PlayParams {
    bool positioned = false;  // has a world position (3D sets attenuate and pan from it)
    core::Vec3 position;
    core::Vec3 axes[3] = {{1, 0, 0}, {0, 1, 0}, {0, 0, 1}};  // emitter rotation rows, for box falloff
    Millibel volume = 0;      // an extra volume (the instance's +0x24), e.g. SNF door weights
};

class System {
public:
    using InstanceId = u32;  // 0 = none

    // dataDir holds SoundHeaders.bin. background = false renders offline: the caller pulls
    // audio with render(), which also does the streaming work.
    System(const big::Library& library, const std::filesystem::path& dataDir, bool background = true);
    ~System();

    const big::Library& library() const { return lib_; }
    Mixer& mixer() { return mixer_; }
    const SceneMix& sceneMix() const { return sceneMix_; }
    const Config& config() const { return config_; }

    // Resources, cached by key; nullptr if missing or unreadable (logged once).
    std::shared_ptr<const SoundSet> set(u32 key);  // with its parents' fields inherited
    std::shared_ptr<const MultiPlayer> multiPlayer(u32 key);
    std::shared_ptr<const Bank> bank(u32 key);
    std::shared_ptr<const k3d::Curve> curve(u32 key);
    const WaveFormat* waveFormat(u32 key);

    // Starts a set, multi-player or wave (`type` is its SLib type). 0 if nothing can play.
    InstanceId play(u32 key, u32 type, const PlayParams& params = {});
    void stop(InstanceId id);  // with the set's fade-out insert when it has one
    bool playing(InstanceId id) const;
    void setPosition(InstanceId id, core::Vec3 position);
    void setVolume(InstanceId id, Millibel volume);
    void setListener(const Listener& listener) { listener_ = listener; }
    // Global game parameters 0..31 (the table at 0xD9C794, set by gamecode through
    // slib::ai +0x88 with index 0x96 + n); user inserts read them. All 0 until set.
    void setGameParam(u32 index, f32 value) {
        if (index < 32) gameParams_[index] = value;
    }
    const Listener& listener() const { return listener_; }

    // Game thread, once per frame: delays, sequences, fades, 3D and bus levels -> voice gains.
    void update(f32 dt);
    // Audio thread (or the offline renderer): interleaved stereo float at outputRate().
    void render(f32* out, u32 frames);
    u32 outputRate() const { return mixer_.outputRate(); }

    size_t instanceCount() const { return instances_.size(); }
    size_t voiceCount() const { return mixer_.voiceCount(); }
    size_t streamCount() const { return streamer_.activeStreams(); }
    std::string describe(InstanceId id) const;  // "Amb_SafeHouse_Room_Hall.set -312 mB" for logs

private:
    struct Track;
    struct SetPlay;
    struct Instance;
    struct Cursor;  // per-set file selection state (the set resource's +0x34 / +0x3C)

    template <class T, class Parse>
    std::shared_ptr<const T> cached(std::unordered_map<u32, std::shared_ptr<const T>>& cache, u32 key, const char* what,
                                    Parse parse);
    f32 random();  // [0, 1): SLib's table of 2048 random floats (DAT_00DB9360)
    void addSet(Instance& inst, u32 key, int depth);
    void addChild(Instance& inst, u32 key, u32 type, int depth);
    void startSet(SetPlay& sp);
    bool startTrack(SetPlay& sp, u32 slot, bool withDelay);
    void advanceSequence(SetPlay& sp);
    Millibel fade(const Instance& inst, const SetPlay& sp) const;
    Millibel userVolume(const Instance& inst, const SetPlay& sp) const;
    void applyGains(Instance& inst);

    const big::Library& lib_;
    Config config_;
    SceneMix sceneMix_;
    SoundHeaders headers_;
    Mixer mixer_;
    Streamer streamer_;
    bool background_;
    Listener listener_;
    std::vector<std::unique_ptr<Instance>> instances_;
    InstanceId nextId_ = 1;
    u32 rng_ = 0x2545F491;
    f32 gameParams_[32] = {};
    std::unordered_map<u32, std::shared_ptr<const SoundSet>> sets_;
    std::unordered_map<u32, std::shared_ptr<const MultiPlayer>> multiPlayers_;
    std::unordered_map<u32, std::shared_ptr<const Bank>> banks_;
    std::unordered_map<u32, std::shared_ptr<const k3d::Curve>> curves_;
    std::unordered_map<u32, WaveFormat> waveFormats_;
    std::unordered_map<u32, std::unique_ptr<Cursor>> cursors_;
    std::unordered_set<u32> failed_;
};

}  // namespace snd
