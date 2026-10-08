#pragma once

#include <array>

#include "core/math.h"
#include "snd/slib/set.h"

namespace snd {

// One output pair for each source channel. The PC mastering voice has two speakers;
// the exe first writes two pan coordinates per source channel (0x5F2BB0), then
// converts the first coordinate to the stereo speaker levels (0x5D39C0/0x5D3D90).
struct PanPair {
    f32 left = 0;
    f32 right = 0;
};

struct PanThresholds {
    std::array<f32, 2> inner{0.0436194f, 0.0436194f};
    std::array<f32, 2> outer{0.996195f, 0.996195f};
};

// Mirrors the single-micro path of 0x5F2BB0/0x5F2EA0. The source is positioned;
// unpositioned voices keep the mixer's ordinary 2D routing.
std::array<PanPair, 8> positionedPan(const Insert::Pan& pan, u32 flags, core::Vec3 source,
                                      core::Vec3 listener, core::Vec3 forward, core::Vec3 up,
                                      const PanThresholds& thresholds, const Volume3d* volume,
                                      const core::Vec3 sourceAxes[3]);

// 0x5F2980: an unpositioned sound uses fixed per-channel positions, or draws
// from the insert's spread bounds when its random-pan flag is set.
std::array<PanPair, 8> unpositionedPan(const Insert::Pan& pan, u32 flags, u32 channels,
                                       const std::array<f32, 16>& draws);

}  // namespace snd
