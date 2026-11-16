#pragma once

#include <array>

#include "Gear/Math/Math.h"
#include "Sound/SLib/Resources/Set.h"

namespace LyN::Sound {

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

// A snapshot's type-0 group insert on the set's bus (mix_group_inserts.h, 0x5F26E0): each side's scale, minimum and
// maximum move from the pan insert's own toward these by the weight. values: scale 0, scale 1, minimum 0,
// minimum 1, maximum 0, maximum 1.
struct PanBoundsOverride {
    std::array<f32, 6> values{};
    f32 weight = 0;
};

// Mirrors the single-micro path of 0x5F2BB0/0x5F2EA0. The source is positioned;
// unpositioned voices keep the mixer's ordinary 2D routing.
std::array<PanPair, 8> positionedPan(const Insert::Pan& pan, u32 flags, Gear::Vec3 source, Gear::Vec3 listener,
                                     Gear::Vec3 forward, Gear::Vec3 up, const PanThresholds& thresholds,
                                     const Volume3d* volume, const Gear::Vec3 sourceAxes[3],
                                     const PanBoundsOverride* over = nullptr);

// 0x5F2980: an unpositioned sound uses fixed per-channel positions, or draws
// from the insert's spread bounds when its random-pan flag is set.
// The speaker levels of one pan coordinate (-1 left .. 1 right; 0x5D3D90), what 0x5D4A70 turns the value that a user
// insert's target 3 (0x5E1DF0) leaves on a source channel into
PanPair panFromCoordinate(f32 coordinate);

std::array<PanPair, 8> unpositionedPan(const Insert::Pan& pan, u32 flags, u32 channels,
                                       const std::array<f32, 16>& draws);

}  // namespace LyN::Sound
