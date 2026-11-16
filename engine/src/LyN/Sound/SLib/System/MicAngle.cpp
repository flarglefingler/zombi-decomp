#include "Sound/SLib/System/MicAngle.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace LyN::Sound {

namespace {

constexpr f32 kRadiansToDegrees = std::bit_cast<f32>(0x42652EE1u);  // 0x00C8C964
constexpr f32 kPi = std::bit_cast<f32>(0x40490FDBu);                // 0x00C6C3C0

// 0x5F6340's two terms and 0x5F6450's cutoff terms clamp the argument to the curve's own x range
f32 clampTo(const LyN::K3D::Curve& curve, f32 x) {
    if (x - curve.minX < 0.0f) x = curve.minX;
    if (curve.maxX - x < 0.0f) x = curve.maxX;
    return x;
}

// 0x5F6340: the level in millibels, the angle curve's value times 100 and the distance curve's, each rounded half away
// from zero
i32 levelOf(const MicAngleMicro& m, f32 distance, f32 angle) {
    i32 level = 0;
    if (m.volumeAngle) {
        const f32 v = m.volumeAngle->evaluate(clampTo(*m.volumeAngle, angle)) * 100.0f;
        level = i32(v <= 0.0f ? v - 0.5f : v + 0.5f);
    }

    if (m.volumeDistance) {
        const f32 v = m.volumeDistance->evaluate(clampTo(*m.volumeDistance, distance)) * 100.0f;
        return i32(0.0f < v ? v + 0.5f : v - 0.5f) + level;
    }

    return level;
}

}  // namespace

MicAngleResult micAngle(Gear::Vec3 source, std::span<const MicAngleMicro> micros) {
    MicAngleResult out;
    i32 levels[6];
    for (i32& l : levels) l = -10000;
    f32 weightSum = 0.0f;     // [EBP-0x10]
    f32 weightedSum = 0.0f;   // [EBP-0xC]
    for (const MicAngleMicro& m : micros) {
        if (!m.inMask || !m.configured) continue;

        // The vector from the micro to the source (the source's own offset, 0x5C7030, is none)
        const f32 x = (0.0f + source.x) - m.position.x;
        const f32 y = (0.0f + source.y) - m.position.y;
        const f32 z = (0.0f + source.z) - m.position.z;
        const f32 distanceSq = (y * y + x * x) + z * z;
        const f32 distance = std::sqrt(distanceSq);
        f32 weight = 1.0e-7f < std::fabs(distance) ? 1.0f / distance : 100000.0f;

        // 0x5E0830: the micro's level scales the weight
        weight = mbToLinear(m.level) * weight;
        if (weight < 1.0e-7f)
            weight = 0.0f;
        else if (1.0e6f < weight)
            weight = 1.0e6f;

        // The angle against the micro's forward axis, in degrees
        const f32 forwardSq = (m.forward.y * m.forward.y + m.forward.x * m.forward.x) + m.forward.z * m.forward.z;
        const f32 dot = (m.forward.y * y + m.forward.x * x) + m.forward.z * z;
        const f32 product = forwardSq * distanceSq;
        f32 radians;

        if (-product < 0.0f) {
            const f32 cosine = dot / std::sqrt(product);
            if (cosine < 1.0f)
                radians = -1.0f < cosine ? std::acos(cosine) : kPi;
            else
                radians = 0.0f;
        } else {
            radians = std::acos(0.0f);  // (a source on the micro, or an axis of no length: acosf(0), 90 degrees)
        }

        const f32 angle = radians * kRadiansToDegrees;
        const i32 level = levelOf(m, distance, angle);
        if (m.filterAngle || m.filterDistance) {
            f32 cutoff = 20000.0f;  // 0x00C8C594
            if (m.filterAngle) cutoff = m.filterAngle->evaluate(clampTo(*m.filterAngle, angle));
            if (m.filterDistance) {
                const f32 byDistance = m.filterDistance->evaluate(clampTo(*m.filterDistance, distance));
                if (!(cutoff <= byDistance)) cutoff = byDistance;
            }

            weightSum = weight + weightSum;
            weightedSum = cutoff * weight + weightedSum;
        }

        if (m.index < 6) {
            out.levels.push_back({m.index, 0});
            levels[m.index] = std::max(levels[m.index], level);
        }
    }

    if (out.levels.empty()) return out;
    out.applied = true;

    // The mean cutoff, truncated by the exe's FISTP (toward zero); with no cutoff curve it is 0 / 0, which that
    // instruction stores as 0
    const f32 mean = weightedSum / weightSum;
    out.cutoff = std::isnan(mean) ? 0u : u32(i64(mean));
    for (MicAngleResult::Level& l : out.levels) l.level = levels[l.micro];

    return out;
}

}  // namespace LyN::Sound
