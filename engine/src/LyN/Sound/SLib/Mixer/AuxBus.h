#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

#include "Gear/Types.h"
#include "K3D/Curve.h"
#include "Sound/SLib/Resources/Smx.h"

// SLib's auxiliary buses and the two effects they run (the room reverb and the echo).
//   EchoSettings, Echo       the echo of an aux slot (effect class 0): its parameters and a delay-line model of it.
//   ReverbSettings, Reverb   the room reverb of an aux slot (effect class 1): its parameters and a stereo comb model.
//   AuxBus                   one bus per aux slot: picks the snapshot's effect preset, sums the group sends and runs
//                            the effect's own transition (0x5DDF90); it hands the mixer the settings to apply.
// Was: Echo.h (EchoSettings, Echo), Reverb.h (ReverbSettings, Reverb), AuxBus.h (AuxBus). The AuxBus block comes
// last so that the effect classes it returns are declared before it.
// Docs: docs/deviations.md (11: the effects are functional models, not XAPOFX bit-exact),
// docs/formats/sound.md (Environmental processing, the project mix's class 3).

namespace LyN::Sound {

// The echo effect of an aux slot (SLib's effect type 0, class 0x5EC5B0; XAPOFX's FXEcho in the original).
// Its parameters are the preset's: the aux voice's level (mB), the delay in seconds (×1000, clamped to
// 1..2000 ms by 0x5D73B0) and the feedback (clamped to 0..1), with the wet/dry mix fixed at 1 (0x5D73B0
// writes 1.0), since the sound itself reaches the output on its own. The delay line is a functional model
// of FXEcho: each repeat is the last one times the feedback, delayed; XAPOFX's own arithmetic is not
// public (docs/deviations.md 11).
struct EchoSettings {
    bool enabled = false;
    f32 wetGain = 0;  // the aux voice's volume (linear)
    f32 delayMs = 100;
    f32 feedback = 0.5f;
};

class Echo {
public:
    explicit Echo(u32 sampleRate);
    void set(const EchoSettings& settings) { settings_ = settings; }

    // Adds the echo of the interleaved stereo `sends` to `output`
    void process(f32* output, const f32* sends, u32 frames);

private:
    u32 sampleRate_;
    EchoSettings settings_;
    std::vector<f32> line_[2];  // per channel: what has been output (the repeats), a ring
    size_t cursor_ = 0;
};

// The room preset comes from an .smx aux effect (0x5EA460 -> 0x5EBE20 -> 0x5F9490).
// The original processes it with XAPOFX. This stereo delay network consumes its actual
// timing, gain, decay, filter, density and room-size parameters, but is not XAPOFX bit-exact.
struct ReverbSettings {
    bool enabled = false;
    f32 wetGain = 0;
    u32 reflectionsDelayMs = 0;
    u8 reverbDelayMs = 0;
    f32 roomFilterHz = 5000;
    f32 roomMainDb = 0;
    f32 roomHFDb = 0;
    f32 reflectionsDb = 0;
    f32 reverbDb = 0;
    f32 decaySec = 1;
    f32 density = 100;
    f32 roomSize = 70;
};

class Reverb {
public:
    explicit Reverb(u32 sampleRate);
    void set(const ReverbSettings& settings) { settings_ = settings; }
    void process(f32* output, const f32* sends, u32 frames);

private:
    // The parallel feedback combs of the late reverb (each one a delay line with a damping filter)
    static constexpr int kCombCount = 4;

    struct Comb {
        std::vector<f32> delay;
        size_t cursor = 0;
        f32 damped = 0;
    };

    u32 sampleRate_;
    ReverbSettings settings_;
    std::vector<f32> predelay_;
    size_t preCursor_ = 0;
    std::array<Comb, kCombCount> combs_;
};

// SLib's auxiliary bus (0x5DDF90): snapshot selection and the effect's own transition. One bus per aux
// slot: the native mixer processes the type-1 reverb on slot 0 and the type-0 echo on slot 1 (DSP
// deviation 11); the other classes are not routed. A slot with no snapshot preset falls back to the project
// mix's (0x5D6B70), class 3: no effect, whose aux voice is silent, so the room's reverb fades out when the
// player leaves for an area whose mix has no reverb.
class AuxBus {
public:
    using CurveGet = std::function<std::shared_ptr<const LyN::K3D::Curve>(u32)>;
    explicit AuxBus(u32 slot = 0) : slot_(slot) {}

    void begin(const SceneMix& base);
    void contribute(const SceneMix& mix, f32 weight);
    ReverbSettings update(f32 dt, const SceneMix& base, const CurveGet& curveGet);
    SceneMix::Group::AuxSend groupSend(const SceneMix& base, u32 group) const;

    const SceneMix::ReverbPreset& preset() const { return output_; }

    // The type-0 echo the last update left (disabled for another effect class)
    EchoSettings echo() const;

private:
    u32 slot_;
    struct Send {
        SceneMix::Group::AuxSend value;
        u32 priority = 0;
    };

    std::unordered_map<u32, Send> sends_;
    std::optional<SceneMix::ReverbPreset> candidate_, current_, next_;
    SceneMix::ReverbPreset output_;
    const SceneMix* candidateMix_ = nullptr;
    u32 priority_ = 0;
    u32 count_ = 0;
    f32 weight_ = 0;

    // The slot's transition (the state function +0x120): 0x5DE5A0 fades the effect in, 0x5DE6B0 blends it
    // into another of its class, and 0x5DE620 -> 0x5DE520 -> 0x5DE5A0 fades it out, swaps it for one of
    // another class (the room reverb for the project's no-effect class, or back) and fades that in
    enum class State { Idle, FadeIn, Blend, FadeOut, Swap };
    State state_ = State::Idle;
    u32 curveKey_ = 0;
    std::shared_ptr<const LyN::K3D::Curve> curve_;
    f32 curveScale_ = 1;
    f32 time_ = 0;
    f32 blend_ = 0;
    f32 gain_ = 0;
};

}  // namespace LyN::Sound
