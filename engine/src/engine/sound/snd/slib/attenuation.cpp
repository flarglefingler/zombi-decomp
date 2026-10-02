#include "snd/slib/attenuation.h"

#include <cmath>

namespace snd {

Millibel attenuationAxis(const Volume3d& v, u32 axis, f32 d, f32 rolloff) {
    const f32 nearD = v.range[axis][0];
    const f32 midD = v.range[axis][1];
    const f32 farD = v.range[axis][2];
    if (d <= nearD) return 0;
    if (d <= midD) {
        return roundAway(rolloff * log10Table(nearD / d) * 1000.0f * v.rolloff[axis]);
    }
    if (farD <= 0) return linearToMb(v.gainMid[axis]);
    if (std::fabs(rolloff - 1.0f) <= 1e-7f) return linearToMb((midD - d) * v.slope[axis] + v.gainMid[axis]);
    // Another global rolloff: the gain at mid follows the log part (the exe caches this per
    // instance; the powf's arguments are reconstructed: 10^(mB/2000) of the log formula).
    const f32 gainAtMid = std::pow(nearD / midD, rolloff * v.rolloff[axis] * 0.5f);
    const f32 slope = gainAtMid / (farD - midD);
    return linearToMb((midD - d) * slope + gainAtMid);
}

Millibel attenuation(const Volume3d& v, core::Vec3 source, const core::Vec3 axes[3], core::Vec3 listener, f32 rolloff) {
    const core::Vec3 delta = listener - source;
    if (v.flags & 1) return attenuationAxis(v, 0, core::length(delta), rolloff);
    if ((v.flags & 0xE) == 0) return 0;
    i64 sum = 0;
    for (u32 i = 0; i < 3; i++) {
        if (v.flags & (2u << i)) sum += attenuationAxis(v, i, std::fabs(core::dot(axes[i], delta)), rolloff);
    }
    return clampMb(sum);
}

}  // namespace snd
