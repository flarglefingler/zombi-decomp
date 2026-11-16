#pragma once

#include "K3D/Curve.h"
#include "Sound/SLib/Resources/Smx.h"

// The volume a scene-mix snapshot takes from a curve of a game value (tag 19, SceneMix::ParamVolume).
// A snapshot instance that has the object (0x5DB9C0's +0x168, made at its start by 0x5DC280 -> 0x5EF9F0)
// steps it every update before it takes its weight (0x5DBF40 -> 0x5EF6D0): the source (the time, an
// instance parameter or a global parameter, 0x5EF840) is smoothed, the curve is read at it (0x5EF8B0) and
// the curve's y, in dB, is added to the instance's volume (0x5EF7F0), round(y x 100) mB. Three shipped
// mixes carry it: the heavy rain's, the rain objects' and the radio music's dip.
namespace LyN::Sound {

struct ParamVolumeState {
    int state = 0;     // +0x00: 0 following the source, 1 held, 2 moving to the object's target
    f32 source = 0;    // +0x04: the source's value (the time, summed, for source 0)
    f32 smoothed = 0;  // +0x08: the smoothed x (in state 2 the speed of the move)
    f32 y = 0;         // +0x0C: the curve's value
};

// The values a snapshot's source can name. `instance` are the instance parameters 0..15 (+0xDC), `global`
// the global parameters 0..31 (0xD9C7E0).
struct ParamVolumeSources {
    const f32* instance = nullptr;
    const f32* global = nullptr;
};

ParamVolumeState startParamVolume(const LyN::K3D::Curve* curve);  // 0x5EF9F0

// 0x5EF6D0: one update by `dt` (SLib's frame time); returns the millibels to add to the instance's volume.
Millibel stepParamVolume(ParamVolumeState& state, const SceneMix::ParamVolume& config, const LyN::K3D::Curve* curve,
                         const ParamVolumeSources& sources, f32 dt);

}  // namespace LyN::Sound
