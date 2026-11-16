#include "Sound/SLib/Mixer/mix_param_volume.h"

namespace LyN::Sound {

namespace {

// 0x5EF840: the source's value into +4, then +8 moves toward it by the smoothing factor.
void follow(ParamVolumeState& state, const SceneMix::ParamVolume& config, const ParamVolumeSources& sources, f32 dt) {
    const u32 source = config.source;
    if (source == 0) {
        state.source += dt;
    } else if (source <= 0x10) {
        state.source = sources.instance ? sources.instance[source - 1] : 0.0f;  // instance +0xD8 + source x 4
    } else if (source <= 0x30) {
        state.source = sources.global ? sources.global[source - 0x11] : 0.0f;   // 0xD9C79C + source x 4
    }

    state.smoothed = (state.source - state.smoothed) * config.smooth + state.smoothed;
}

// 0x5EF8B0: the curve at the smoothed x. Beyond the curve's range the object's mode decides.
void evaluate(ParamVolumeState& state, const SceneMix::ParamVolume& config, const LyN::K3D::Curve& curve) {
    f32 x = state.smoothed;
    const f32 lo = curve.minX, hi = curve.maxX;
    if (lo <= x && x <= hi) {
        state.y = curve.evaluate(x);
        return;
    }

    const f32 bound = x < lo ? lo : hi;
    switch (config.mode) {
        case 0:  // wraps around
            if (x < lo) {
                do x += hi - lo;
                while (x < lo);
            } else {
                do x -= hi - lo;
                while (hi < x);
            }

            state.smoothed = x;
            state.y = curve.evaluate(x);
            return;
        case 1:  // holds the end and stops following
            state.smoothed = bound;
            state.y = curve.evaluate(bound);
            state.state = 1;
            return;
        case 3:  // moves from the value it has to the object's target at a rate of target - y over `rate` s
            state.state = 2;
            state.smoothed = (config.target - state.y) / config.rate;
            return;
        default:  // clamps
            state.smoothed = bound;
            state.y = curve.evaluate(bound);
            return;
    }
}

// 0x5EF7F0: unless the object is muted, round(y x 100) mB
Millibel apply(const ParamVolumeState& state, const SceneMix::ParamVolume& config) {
    if (config.mute != 0) return 0;
    return roundAway(state.y * 100.0f);
}

}  // namespace

ParamVolumeState startParamVolume(const LyN::K3D::Curve* curve) {
    ParamVolumeState state;
    const f32 start = curve ? curve->minX : 0.0f;
    state.source = start;
    state.smoothed = start;
    state.y = curve ? curve->evaluate(start) : 0.0f;

    return state;
}

Millibel stepParamVolume(ParamVolumeState& state, const SceneMix::ParamVolume& config, const LyN::K3D::Curve* curve,
                         const ParamVolumeSources& sources, f32 dt) {
    switch (state.state) {
        case 0:
            if (!curve) return 0;  // the object's curve (+0x18) is 0: nothing happens
            follow(state, config, sources, dt);
            evaluate(state, config, *curve);
            return apply(state, config);
        case 1:
            return apply(state, config);
        case 2: {
            const f32 speed = state.smoothed;
            state.y = dt * speed + state.y;
            if ((0.0f < speed && config.target <= state.y) || (speed < 0.0f && state.y <= config.target)) {
                state.state = 1;
                state.y = config.target;
            }

            return apply(state, config);
        }
        default:
            return 0;
    }
}

}  // namespace LyN::Sound
