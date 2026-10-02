#pragma once

#include "core/math.h"
#include "snd/slib/set.h"

// Distance attenuation of the 3D volume insert (SLib_insert_instance_3dVolume).
namespace snd {

// The gain in mB for one axis at distance d (0x5F3830), with the global SND_Rolloff factor
// (default.cfg leaves it at 1.0):
//   d <= near        0
//   near < d <= mid  round(rolloff * 1000 * rolloff[i] * log10(near / d))
//   d > mid          linearToMb(gainMid[i] + (mid - d) * slope[i]); stays at gainMid when
//                    far <= 0 (a far of -1 means "never fades out")
// When SND_Rolloff isn't 1 the exe recomputes the linear part so it still meets the log part
// at mid; that branch is ported too. Scene-mix overrides of near/mid/far and the per-axis
// .crv replacements aren't applied (no shipped data found using them on emitters).
Millibel attenuationAxis(const Volume3d& v, u32 axis, f32 distance, f32 rolloff = 1.0f);

// The whole insert (0x5F3C30): spherical (flags bit 0) uses the distance between listener and
// source; per-axis mode (bits 1..3) sums, over each enabled axis i, the gain at
// |dot(axis_i, listener - source)|, which gives box-shaped falloff. `axes` are the emitter's
// rotation rows (unit length).
Millibel attenuation(const Volume3d& v, core::Vec3 source, const core::Vec3 axes[3], core::Vec3 listener,
                     f32 rolloff = 1.0f);

}  // namespace snd
