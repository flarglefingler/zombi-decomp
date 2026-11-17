#pragma once

#include <array>

#include "Gear/Math/Math.h"
#include "K3D/Curve.h"
#include "Sound/SLib/Resources/Set.h"

// Where a sound sits: the distance attenuation of the 3D volume insert (attenuation, attenuationAxis, with the
// Volume3dScale a snapshot's type-2 group insert applies) and the speaker levels of the pan insert (positionedPan
// for a positioned source, unpositionedPan for a fixed or random one, panFromCoordinate for a single coordinate; the
// PanPair is one output pair, PanThresholds and PanBoundsOverride tune the pan).
// Was: attenuation.h / attenuation.cpp, pan.h / pan.cpp.
// Specified in docs/formats/sound.md (the 3D volume and pan inserts); the snapshots' group inserts are in Mix.h.

namespace LyN::Sound {

// The most source channels the pan insert places (the mastering voice's matrix: one pair of speaker levels each)
constexpr u32 kPanChannels = 8;

// Distance attenuation of the 3D volume insert (SLib_insert_instance_3dVolume).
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
// A snapshot's type-2 group insert on the set's bus (Mix.h; 0x5FB4D0 and the start of 0x5F3830): the
// near distance, the mid-near and far-mid spans and the rolloff are scaled by its four factors, by its weight.
struct Volume3dScale {
    f32 nearFactor = 1, midFactor = 1, farFactor = 1, rolloffFactor = 1;
    f32 weight = 0;
};

Millibel attenuationAxis(const Volume3d& volume, u32 axis, f32 distance, f32 rolloff = 1.0f,
                         const LyN::K3D::Curve* curve = nullptr, const Volume3dScale* scale = nullptr);

// The whole insert (0x5F3C30): spherical (flags bit 0) uses the distance between listener and
// source; per-axis mode (bits 1..3) sums, over each enabled axis i, the gain at
// |dot(axis_i, listener - source)|, which gives box-shaped falloff. `axes` are the emitter's
// rotation rows (unit length).
Millibel attenuation(const Volume3d& volume, Gear::Vec3 source, const Gear::Vec3 axes[3], Gear::Vec3 listener,
                     f32 rolloff = 1.0f, const std::array<const LyN::K3D::Curve*, 3>& curves = {},
                     const Volume3dScale* scale = nullptr);

// One output pair for each source channel. The PC mastering voice has two speakers;
// the exe first writes two pan coordinates per source channel (0x5F2BB0), then
// converts the first coordinate to the stereo speaker levels (0x5D39C0/0x5D3D90).
struct PanPair {
    f32 left = 0;
    f32 right = 0;
};

// The two angular dead zones of the pan (the micro's +0x10 and +0x18, 0x5F3310): a direction whose dot with the
// side's axis is within `inner` pans to the centre, one beyond `outer` pans fully to that side. The defaults
// equal sin 2.5 degrees and cos 5 degrees.
struct PanThresholds {
    static constexpr f32 kDefaultInner = 0.0436194f;
    static constexpr f32 kDefaultOuter = 0.996195f;

    std::array<f32, 2> inner{kDefaultInner, kDefaultInner};
    std::array<f32, 2> outer{kDefaultOuter, kDefaultOuter};
};

// A snapshot's type-0 group insert on the set's bus (Mix.h, 0x5F26E0): each side's scale, minimum and
// maximum move from the pan insert's own toward these by the weight. values: scale 0, scale 1, minimum 0,
// minimum 1, maximum 0, maximum 1.
struct PanBoundsOverride {
    std::array<f32, 6> values{};
    f32 weight = 0;
};

// Mirrors the single-micro path of 0x5F2BB0/0x5F2EA0. The source is positioned;
// unpositioned voices keep the mixer's ordinary 2D routing.
std::array<PanPair, kPanChannels> positionedPan(const Insert::Pan& pan, u32 flags, Gear::Vec3 source,
                                                Gear::Vec3 listener, Gear::Vec3 forward, Gear::Vec3 up,
                                                const PanThresholds& thresholds, const Volume3d* volume,
                                                const Gear::Vec3 sourceAxes[3],
                                                const PanBoundsOverride* groupBounds = nullptr);

// 0x5F2980: an unpositioned sound uses fixed per-channel positions, or draws
// from the insert's spread bounds when its random-pan flag is set.
// The speaker levels of one pan coordinate (-1 left .. 1 right; 0x5D3D90), what 0x5D4A70 turns the value that a user
// insert's target 3 (0x5E1DF0) leaves on a source channel into
PanPair panFromCoordinate(f32 coordinate);

std::array<PanPair, kPanChannels> unpositionedPan(const Insert::Pan& pan, u32 flags, u32 channels,
                                                  const std::array<f32, 16>& draws);

}  // namespace LyN::Sound
