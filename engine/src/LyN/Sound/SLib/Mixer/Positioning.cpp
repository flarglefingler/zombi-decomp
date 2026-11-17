#include "Sound/SLib/Mixer/Positioning.h"

#include <algorithm>
#include <cmath>

#include "Sound/SLib/Mixer/Volume.h"

// The distance attenuation of the 3D volume insert (attenuationAxis, attenuation: 0x5F3830, 0x5F3C30) and the pan
// insert's speaker levels (positionedPan: 0x5F2BB0 / 0x5F2EA0 / 0x5F3310, unpositionedPan: 0x5F2980, both through
// stereoLevels: 0x5D3D90). The classes and the formulas are described in Positioning.h.
// Was: attenuation.cpp, pan.cpp.

namespace LyN::Sound {

namespace {

// The 3D volume insert's flags (Volume3d::flags): bit 0 spherical, bits 1..3 per-axis (box) falloff
constexpr u32 kBoxAxisBits = 0xE;

// The pan insert's flags (0x5F2BB0): a channel's flags carry its mode in bits 16 and 17, bit 19 reverses the
// distance blend and bit 20 draws a random position (0x5F2980)
constexpr u32 kPanDynamicBit = 0x10000;         // the insert's flag that computes the dynamic pan (0x5F26E0)
constexpr u32 kPanModeMask = 0x30000;           // a channel's flags: how its coordinate is chosen
constexpr u32 kPanModeDynamic = 0x10000;        // the dynamic pan
constexpr u32 kPanModeFixed = 0x20000;          // the fixed position
constexpr u32 kPanModeDistanceBlend = 0x30000;  // fixed and dynamic, blended by the distance (0x5F30B3..0x5F319D)
constexpr u32 kPanReverseBlend = 0x80000;       // reverses the distance blend (0x5F30B3..0x5F319D)
constexpr u32 kPanRandomPosition = 0x100000;    // draws the position from the spread bounds (0x5F2980)

// 0x5F3830: the log part of the attenuation, in mB for a factor of 10 in the distance
constexpr f32 kLogMillibelsPerDecade = 1000.0f;

// 0x5D3D90: the pan table of 256 entries in mB (DAT_00C8BF20[0..255]); a coordinate spans 255 steps
constexpr int kPanTableLast = 255;           // the last entry, the -10000 mB sentinel
constexpr int kPanTableLastSegment = 254;    // the last interpolated segment
constexpr f32 kPanTableHalfSpan = 127.5f;    // 255 / 2: a coordinate of -1..1 maps to 0..255
constexpr f32 kPanTableMillibels = 1000.0f;  // the entries are 1000 x log10 of the step's ratio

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
    if (index >= kPanTableLast) return -10000;

    return f32(roundAway(kPanTableMillibels * std::log10(f32(kPanTableLast - index) / f32(kPanTableLast))));
}

PanPair stereoLevels(f32 coordinate) {
    // 0x5D3D90 interpolates the 256-entry table in millibels and rounds each
    // speaker's result before 0x5D4A70 adds the source's ordinary volume.
    const f32 position = (std::clamp(coordinate, -1.0f, 1.0f) + 1.0f) * kPanTableHalfSpan;
    const int index = std::clamp(int(std::floor(position)), 0, kPanTableLastSegment);
    const f32 t = std::clamp(position - f32(index), 0.0f, 1.0f);

    const Millibel left = roundAway(tableDb(index) + (tableDb(index + 1) - tableDb(index)) * t);
    const Millibel right =
        roundAway(tableDb(kPanTableLastSegment - index) +
                  (tableDb(kPanTableLast - index) - tableDb(kPanTableLastSegment - index)) * (1.0f - t));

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
    } else if ((flags & kBoxAxisBits) && volume->boxSize >= 1e-7f) {
        int axis = 0;  // the axis the box flags name: 0 when bit 1 is set, else 2 when bit 2 is clear, else 1
        if (!(flags & 2)) {
            if (!(flags & 4))
                axis = 2;
            else
                axis = 1;
        }

        const f32 half = volume->boxSize * 0.5f;
        offset = axes[axis] * std::clamp(Gear::dot(axes[axis], toListener), -half, half);
    }

    return offset;
}

}  // namespace

Millibel attenuationAxis(const Volume3d& volume, u32 axis, f32 distance, f32 rolloff, const LyN::K3D::Curve* curve,
                         const Volume3dScale* scale) {
    if (curve) {  // 0x5F3830: x held to the curve's range, y in dB
        const f32 x = std::min(std::max(distance, curve->minX), curve->maxX);

        return roundAway(curve->evaluate(x) * 100.0f);
    }

    f32 nearDistance = volume.range[axis][0];
    f32 midDistance = volume.range[axis][1];
    f32 farDistance = volume.range[axis][2];
    f32 multiplier = 1.0f;

    if (scale) {
        // 0x5FB4D0 scales the three distances (a far below 0, never fading out, stays), 0x5F3830 moves each
        // toward the scaled one by the weight, and keeps the originals when that leaves them out of order
        const f32 scaledNear = scale->nearFactor * nearDistance;
        const f32 scaledMid = (midDistance - nearDistance) * scale->midFactor + scaledNear;
        const f32 scaledFar =
            farDistance >= 0 ? (farDistance - midDistance) * scale->farFactor + scaledMid : farDistance;
        const f32 scaleWeight = scale->weight;

        const f32 newFar = (scaledFar - farDistance) * scaleWeight + farDistance;
        const f32 newNear = (scaledNear - nearDistance) * scaleWeight + nearDistance;
        const f32 newMid = (scaledMid - midDistance) * scaleWeight + midDistance;
        const f32 upper = 0.0f <= newFar ? newFar : newMid;

        if (!(newMid < newNear) && !(upper < newMid)) {
            nearDistance = newNear;
            midDistance = newMid;
            farDistance = newFar;
        }

        multiplier = (scale->rolloffFactor - 1.0f) * scaleWeight + 1.0f;
    }

    if (distance <= nearDistance) return 0;

    if (distance <= midDistance) {
        return roundAway(rolloff * log10Table(nearDistance / distance) * kLogMillibelsPerDecade * volume.rolloff[axis] *
                         multiplier);
    }

    if (farDistance <= 0) return linearToMb(volume.gainMid[axis]);

    const f32 factor = rolloff * multiplier;
    if (std::fabs(factor - 1.0f) <= 1e-7f)
        return linearToMb((midDistance - distance) * volume.slope[axis] + volume.gainMid[axis]);

    // Another global rolloff: the gain at mid follows the log part (the exe caches this per
    // instance; the powf's arguments are reconstructed: 10^(mB/2000) of the log formula).
    const f32 gainAtMid = std::pow(nearDistance / midDistance, factor * volume.rolloff[axis] * 0.5f);
    const f32 slope = gainAtMid / (farDistance - midDistance);

    return linearToMb((midDistance - distance) * slope + gainAtMid);
}

Millibel attenuation(const Volume3d& volume, Gear::Vec3 source, const Gear::Vec3 axes[3], Gear::Vec3 listener,
                     f32 rolloff, const std::array<const LyN::K3D::Curve*, 3>& curves, const Volume3dScale* scale) {
    const Gear::Vec3 delta = listener - source;
    if (volume.flags & 1) return attenuationAxis(volume, 0, Gear::length(delta), rolloff, curves[0], scale);

    if ((volume.flags & kBoxAxisBits) == 0) return 0;

    i64 sum = 0;
    for (u32 i = 0; i < 3; i++) {
        if (volume.flags & (2u << i))
            sum += attenuationAxis(volume, i, std::fabs(Gear::dot(axes[i], delta)), rolloff, curves[i], scale);
    }

    return clampMb(sum);
}

PanPair panFromCoordinate(f32 coordinate) { return stereoLevels(coordinate); }

std::array<PanPair, kPanChannels> positionedPan(const Insert::Pan& pan, u32 flags, Gear::Vec3 source,
                                                Gear::Vec3 listener, Gear::Vec3 forward, Gear::Vec3 up,
                                                const PanThresholds& thresholds, const Volume3d* volume,
                                                const Gear::Vec3 sourceAxes[3], const PanBoundsOverride* groupBounds) {
    std::array<PanPair, kPanChannels> result{};

    source = source + volumePanOffset(volume, sourceAxes, source, listener);

    const Gear::Vec3 delta = source - listener;
    const f32 length = Gear::length(delta);
    const Gear::Vec3 unit = length >= 1e-5f ? delta * (1.0f / length) : Gear::Vec3{};
    const Gear::Vec3 right = Gear::normalize(Gear::cross(forward, up));
    const std::array<Gear::Vec3, 2> axes{right, Gear::normalize(forward)};
    f32 dynamic[2]{};

    if (flags & kPanDynamicBit) {
        for (int side = 0; side < 2; side++) {
            // 0x5F26E0 turns each side's min/max into a midpoint and a half-span.
            // The global pan scale at SLib +0x2C is 1 (0x5C0290).
            if (length < 1e-5f) {
                dynamic[side] = 0;  // 0x5F3310 returns zero before applying the bounds.
                continue;
            }

            const f32 aim =
                directionCoordinate(Gear::dot(unit, axes[side]), thresholds.inner[side], thresholds.outer[side]);
            const auto& bounds = pan.bounds[side];
            f32 scale = bounds[0], low = bounds[1], high = bounds[2];

            if (groupBounds) {  // 0x5F26E0: (group - pan) x weight + pan, for each of the three
                scale = (groupBounds->values[side] - scale) * groupBounds->weight + scale;
                low = (groupBounds->values[2 + side] - low) * groupBounds->weight + low;
                high = (groupBounds->values[4 + side] - high) * groupBounds->weight + high;
            }

            dynamic[side] = std::clamp((low + high) * 0.5f + (high - low) * 0.5f * std::clamp(aim * scale, -1.0f, 1.0f),
                                       -1.0f, 1.0f);
        }
    }

    for (size_t channel = 0; channel < result.size(); channel++) {
        const u32 mode = pan.channelFlags[channel] & kPanModeMask;
        f32 coordinate[2]{};

        for (int side = 0; side < 2; side++) {
            const f32 fixed = pan.positions[side][channel];
            if (mode == kPanModeDynamic)
                coordinate[side] = dynamic[side];
            else if (mode == kPanModeFixed)
                coordinate[side] = fixed;
            else if (mode == kPanModeDistanceBlend) {
                // 0x5F30B3..0x5F319D: distance selects the fixed position, bit
                // 0x80000 reverses the blend, and the side's spread scales it.
                const f32 nearDistance = pan.distanceBounds[0], farDistance = pan.distanceBounds[1];
                f32 weight = 0.0f;
                if (length <= nearDistance)
                    weight = 1.0f;
                else if (length >= farDistance)
                    weight = 0.0f;
                else
                    weight = (farDistance - length) / (farDistance - nearDistance);

                if (pan.channelFlags[channel] & kPanReverseBlend) weight = 1.0f - weight;

                coordinate[side] =
                    std::clamp(dynamic[side] + (fixed - dynamic[side]) * weight * pan.bounds[side][3], -1.0f, 1.0f);
            }
        }

        result[channel] = stereoLevels(coordinate[0]);
    }

    return result;
}

std::array<PanPair, kPanChannels> unpositionedPan(const Insert::Pan& pan, u32 flags, u32 channels,
                                                  const std::array<f32, 16>& draws) {
    std::array<PanPair, kPanChannels> result{};

    for (u32 channel = 0; channel < std::min(channels, kPanChannels); channel++) {
        // 0x5F2980 tests the insert flag for mono, each channel flag for stereo.
        const bool random = ((channels < 2 ? flags : pan.channelFlags[channel]) & kPanRandomPosition) != 0;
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
