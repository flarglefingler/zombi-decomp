#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>

#include "K3D/Curve.h"
#include "Sound/SLib/Mixer/Echo.h"
#include "Sound/SLib/Mixer/Reverb.h"
#include "Sound/SLib/Resources/Smx.h"

namespace LyN::Sound {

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
