#include "Sound/SLib/Mixer/attenuation.h"

#include <algorithm>
#include <cmath>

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

}  // namespace LyN::Sound
