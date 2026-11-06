#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>

#include "k3d/curve.h"
#include "snd/slib/reverb.h"
#include "snd/slib/smx.h"

namespace snd {

// SLib's auxiliary bus (0x5DDF90): snapshot selection and the effect's own transition.
// The native mixer currently processes type-1 reverb on slot 0 (DSP deviation 11).
class AuxBus {
public:
    using CurveGet = std::function<std::shared_ptr<const k3d::Curve>(u32)>;

    void begin(const SceneMix& base);
    void contribute(const SceneMix& mix, f32 weight);
    ReverbSettings update(f32 dt, const SceneMix& base, const CurveGet& curveGet);
    SceneMix::Group::AuxSend groupSend(const SceneMix& base, u32 group) const;

    const SceneMix::ReverbPreset& preset() const { return output_; }

private:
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
    enum class State { Idle, FadeIn, Blend };
    State state_ = State::Idle;
    u32 curveKey_ = 0;
    std::shared_ptr<const k3d::Curve> curve_;
    f32 curveScale_ = 1;
    f32 time_ = 0;
    f32 blend_ = 0;
    f32 gain_ = 0;
};

}  // namespace snd
