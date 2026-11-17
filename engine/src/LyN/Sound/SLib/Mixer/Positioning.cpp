#include "Sound/SLib/Mixer/Positioning.h"

#include <algorithm>
#include <cmath>

#include "Sound/SLib/Mixer/Volume.h"

// Positioning (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   attenuation.cpp                    (no class of its own)
//   pan.cpp                            (no class of its own)

namespace LyN::Sound {

Millibel attenuationAxis(const Volume3d& v, u32 axis, f32 d, f32 rolloff, const LyN::K3D::Curve* curve,
                         const Volume3dScale* scale) {
    if (curve) {  // 0x5F3830: x held to the curve's range, y in dB
        const f32 x = std::min(std::max(d, curve->minX), curve->maxX);
        return roundAway(curve->evaluate(x) * 100.0f);
    }

    f32 nearD = v.range[axis][0];
    f32 midD = v.range[axis][1];
    f32 farD = v.range[axis][2];
    f32 multiplier = 1.0f;

    if (scale) {
        // 0x5FB4D0 scales the three distances (a far below 0, never fading out, stays), 0x5F3830 moves each
        // toward the scaled one by the weight, and keeps the originals when that leaves them out of order
        const f32 scaledNear = scale->nearFactor * nearD;
        const f32 scaledMid = (midD - nearD) * scale->midFactor + scaledNear;
        const f32 scaledFar = farD >= 0 ? (farD - midD) * scale->farFactor + scaledMid : farD;
        const f32 w = scale->weight;
        const f32 newFar = (scaledFar - farD) * w + farD;
        const f32 newNear = (scaledNear - nearD) * w + nearD;
        const f32 newMid = (scaledMid - midD) * w + midD;
        const f32 upper = 0.0f <= newFar ? newFar : newMid;

        if (!(newMid < newNear) && !(upper < newMid)) {
            nearD = newNear;
            midD = newMid;
            farD = newFar;
        }

        multiplier = (scale->rolloffFactor - 1.0f) * w + 1.0f;
    }

    if (d <= nearD) return 0;
    if (d <= midD) {
        return roundAway(rolloff * log10Table(nearD / d) * 1000.0f * v.rolloff[axis] * multiplier);
    }

    if (farD <= 0) return linearToMb(v.gainMid[axis]);
    const f32 factor = rolloff * multiplier;
    if (std::fabs(factor - 1.0f) <= 1e-7f) return linearToMb((midD - d) * v.slope[axis] + v.gainMid[axis]);

    // Another global rolloff: the gain at mid follows the log part (the exe caches this per
    // instance; the powf's arguments are reconstructed: 10^(mB/2000) of the log formula).
    const f32 gainAtMid = std::pow(nearD / midD, factor * v.rolloff[axis] * 0.5f);
    const f32 slope = gainAtMid / (farD - midD);

    return linearToMb((midD - d) * slope + gainAtMid);
}

Millibel attenuation(const Volume3d& v, Gear::Vec3 source, const Gear::Vec3 axes[3], Gear::Vec3 listener, f32 rolloff,
                     const std::array<const LyN::K3D::Curve*, 3>& curves, const Volume3dScale* scale) {
    const Gear::Vec3 delta = listener - source;
    if (v.flags & 1) return attenuationAxis(v, 0, Gear::length(delta), rolloff, curves[0], scale);
    if ((v.flags & 0xE) == 0) return 0;
    i64 sum = 0;
    for (u32 i = 0; i < 3; i++) {
        if (v.flags & (2u << i))
            sum += attenuationAxis(v, i, std::fabs(Gear::dot(axes[i], delta)), rolloff, curves[i], scale);
    }

    return clampMb(sum);
}

namespace {

f32 directionCoordinate(f32 dot, f32 inner, f32 outer) {
    // The two angular dead zones at micro +0x10/+0x18, 0x5F3310.
    if (std::fabs(dot) <= inner) return 0;
    if (dot >= outer) return 1;
    if (dot <= -outer) return -1;

    return (dot - std::copysign(inner, dot)) / (outer - inner);
}

f32 tableDb(int index) {
    // DAT_00C8BF20[0..255], consumed by 0x5D3D90. Every entry matches
    // round(1000*log10((255-i)/255)); the last entry is the -10000 mB sentinel.
    if (index >= 255) return -10000;
    return f32(roundAway(1000.0f * std::log10(f32(255 - index) / 255.0f)));
}

PanPair stereoLevels(f32 coordinate) {
    // 0x5D3D90 interpolates the 256-entry table in millibels and rounds each
    // speaker's result before 0x5D4A70 adds the source's ordinary volume.
    const f32 u = (std::clamp(coordinate, -1.0f, 1.0f) + 1.0f) * 127.5f;
    const int i = std::clamp(int(std::floor(u)), 0, 254);
    const f32 t = std::clamp(u - f32(i), 0.0f, 1.0f);
    const Millibel left = roundAway(tableDb(i) + (tableDb(i + 1) - tableDb(i)) * t);
    const Millibel right = roundAway(tableDb(254 - i) + (tableDb(255 - i) - tableDb(254 - i)) * (1.0f - t));

    return {mbToLinear(left), mbToLinear(right)};
}

Gear::Vec3 volumePanOffset(const Volume3d* volume, const Gear::Vec3 axes[3], Gear::Vec3 source, Gear::Vec3 listener) {
    // A 3D-volume insert installs 0x5F40C0 as the source-position callback.
    // Spherical sets (the common case, flags == 1) return zero. Box variants
    // project toward the listener before 0x5F3310 derives the pan coordinate.
    if (!volume) return {};
    const u32 flags = volume->flags;
    const Gear::Vec3 toListener = listener - source;
    Gear::Vec3 offset{};

    if (!(flags & 1)) {
        if (!(flags & 2))
            offset.x =
                axes[0].x * std::clamp(Gear::dot(axes[0], toListener), -volume->range[0][0], volume->range[0][0]);
        if (!(flags & 4))
            offset.y =
                axes[1].y * std::clamp(Gear::dot(axes[1], toListener), -volume->range[1][0], volume->range[1][0]);
        if (!(flags & 8))
            offset.z =
                axes[2].z * std::clamp(Gear::dot(axes[2], toListener), -volume->range[2][0], volume->range[2][0]);
    } else if ((flags & 0xEu) && volume->boxSize >= 1e-7f) {
        const int axis = !(flags & 2) ? (!(flags & 4) ? 2 : 1) : 0;
        const f32 half = volume->boxSize * 0.5f;
        offset = axes[axis] * std::clamp(Gear::dot(axes[axis], toListener), -half, half);
    }

    return offset;
}

}  // namespace

PanPair panFromCoordinate(f32 coordinate) { return stereoLevels(coordinate); }

std::array<PanPair, 8> positionedPan(const Insert::Pan& pan, u32 flags, Gear::Vec3 source, Gear::Vec3 listener,
                                     Gear::Vec3 forward, Gear::Vec3 up, const PanThresholds& thresholds,
                                     const Volume3d* volume, const Gear::Vec3 sourceAxes[3],
                                     const PanBoundsOverride* over) {
    std::array<PanPair, 8> result{};
    source = source + volumePanOffset(volume, sourceAxes, source, listener);
    const Gear::Vec3 delta = source - listener;
    const f32 length = Gear::length(delta);
    const Gear::Vec3 unit = length >= 1e-5f ? delta * (1.0f / length) : Gear::Vec3{};
    const Gear::Vec3 right = Gear::normalize(Gear::cross(forward, up));
    const std::array<Gear::Vec3, 2> axes{right, Gear::normalize(forward)};
    f32 dynamic[2]{};

    if (flags & 0x10000u) {
        for (int side = 0; side < 2; side++) {
            // 0x5F26E0 turns each side's min/max into a midpoint and a half-span.
            // The global pan scale at SLib +0x2C is 1 (0x5C0290).
            if (length < 1e-5f) {
                dynamic[side] = 0; // 0x5F3310 returns zero before applying the bounds.
                continue;
            }

            const f32 aim =
                directionCoordinate(Gear::dot(unit, axes[side]), thresholds.inner[side], thresholds.outer[side]);
            const auto& b = pan.bounds[side];
            f32 scale = b[0], low = b[1], high = b[2];

            if (over) {  // 0x5F26E0: (group - pan) x weight + pan, for each of the three
                scale = (over->values[side] - scale) * over->weight + scale;
                low = (over->values[2 + side] - low) * over->weight + low;
                high = (over->values[4 + side] - high) * over->weight + high;
            }

            dynamic[side] = std::clamp((low + high) * 0.5f + (high - low) * 0.5f * std::clamp(aim * scale, -1.0f, 1.0f),
                                       -1.0f, 1.0f);
        }
    }

    for (size_t channel = 0; channel < result.size(); channel++) {
        const u32 mode = pan.channelFlags[channel] & 0x30000u;
        f32 coordinate[2]{};
        for (int side = 0; side < 2; side++) {
            const f32 fixed = pan.positions[side][channel];
            if (mode == 0x10000u)
                coordinate[side] = dynamic[side];
            else if (mode == 0x20000u)
                coordinate[side] = fixed;
            else if (mode == 0x30000u) {
                // 0x5F30B3..0x5F319D: distance selects the fixed position, bit
                // 0x80000 reverses the blend, and the side's spread scales it.
                const f32 near = pan.distanceBounds[0], far = pan.distanceBounds[1];
                f32 weight = length <= near ? 1.0f : length >= far ? 0.0f : (far - length) / (far - near);
                if (pan.channelFlags[channel] & 0x80000u) weight = 1.0f - weight;
                coordinate[side] =
                    std::clamp(dynamic[side] + (fixed - dynamic[side]) * weight * pan.bounds[side][3], -1.0f, 1.0f);
            }
        }

        result[channel] = stereoLevels(coordinate[0]);
    }

    return result;
}

std::array<PanPair, 8> unpositionedPan(const Insert::Pan& pan, u32 flags, u32 channels,
                                       const std::array<f32, 16>& draws) {
    std::array<PanPair, 8> result{};
    for (u32 channel = 0; channel < std::min(channels, 8u); channel++) {
        // 0x5F2980 tests the insert flag for mono, each channel flag for stereo.
        const bool random = ((channels < 2 ? flags : pan.channelFlags[channel]) & 0x100000u) != 0;
        f32 coordinate = pan.positions[0][channel];
        if (random) {
            // File +0x78/+0x80 are the first axis's low/high spread endpoints.
            coordinate = pan.spread[0] + (pan.spread[2] - pan.spread[0]) * draws[channel * 2];
        }

        result[channel] = stereoLevels(coordinate);
    }

    return result;
}

}  // namespace LyN::Sound
