#pragma once

#include <array>

#include "Gear/Math/Math.h"
#include "K3D/Curve.h"
#include "Sound/SLib/Resources/Set.h"

// Distance attenuation of the 3D volume insert (SLib_insert_instance_3dVolume).
namespace LyN::Sound {

// The gain in mB for one axis at distance d (0x5F3830), with the global SND_Rolloff factor
// (default.cfg leaves it at 1.0):
//   d <= near        0
//   near < d <= mid  round(rolloff * 1000 * rolloff[i] * log10(near / d))
//   d > mid          linearToMb(gainMid[i] + (mid - d) * slope[i]); stays at gainMid when
//                    far <= 0 (a far of -1 means "never fades out")
// When SND_Rolloff isn't 1 the exe recomputes the linear part so it still meets the log part
// at mid; that branch is ported too. A version-3 insert may name a curve for an axis (Volume3d::curves, the
// resource's +0x14..): the gain is then the curve in dB at the distance, held to the curve's x range, rounded
// to mB, and none of the above applies (0x5F3830's first branch). Thirteen shipped sets name one (the zombie
// body-fall sets, both helicopter loops). Scene-mix overrides of near/mid/far aren't applied.
// A snapshot's type-2 group insert on the set's bus (mix_group_inserts.h; 0x5FB4D0 and the start of 0x5F3830): the
// near distance, the mid-near and far-mid spans and the rolloff are scaled by its four factors, by its weight.
struct Volume3dScale {
    f32 nearFactor = 1, midFactor = 1, farFactor = 1, rolloffFactor = 1;
    f32 weight = 0;
};

Millibel attenuationAxis(const Volume3d& v, u32 axis, f32 distance, f32 rolloff = 1.0f,
                         const LyN::K3D::Curve* curve = nullptr, const Volume3dScale* scale = nullptr);

// The whole insert (0x5F3C30): spherical (flags bit 0) uses the distance between listener and
// source; per-axis mode (bits 1..3) sums, over each enabled axis i, the gain at
// |dot(axis_i, listener - source)|, which gives box-shaped falloff. `axes` are the emitter's
// rotation rows (unit length).
Millibel attenuation(const Volume3d& v, Gear::Vec3 source, const Gear::Vec3 axes[3], Gear::Vec3 listener,
                     f32 rolloff = 1.0f, const std::array<const LyN::K3D::Curve*, 3>& curves = {},
                     const Volume3dScale* scale = nullptr);

}  // namespace LyN::Sound
