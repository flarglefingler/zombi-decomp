#pragma once

#include <algorithm>
#include <cmath>

#include "core/types.h"

// Volumes in SLib are integer millibels (mB = 100 x dB = 2000 x log10(gain)), clamped to
// [-10000, +600]; -10000 means silence. Everything is added in mB and only converted to a
// linear gain at the voice, like the original, so the formulas can be ported one to one.
namespace snd {

using Millibel = i32;

constexpr Millibel kSilence = -10000;  // the floor every SLib volume clamps to
constexpr Millibel kMaxVolume = 600;
// SND_EmulationThreshold (default.cfg): voices quieter than this are virtualised, i.e. keep
// running without being heard.
constexpr Millibel kEmulationThreshold = -6500;

inline Millibel clampMb(i64 mb) { return Millibel(std::clamp<i64>(mb, kSilence, kMaxVolume)); }

// Round half away from zero, as the exe does before every float -> mB conversion
// ("if (f <= 0) f -= 0.5 else f += 0.5", then truncate).
inline i32 roundAway(f32 f) { return i32(f <= 0 ? f - 0.5f : f + 0.5f); }

// Linear gain -> mB (0x5C2C30). The exe interpolates a 256-entry table of 2000*log10(g);
// this computes the same curve directly, with the same limits: a gain that rounds to less
// than 1e-5 is silence, above 1.99217 is +600.
inline Millibel linearToMb(f32 gain) {
    const i32 scaled = roundAway(gain * 100000.0f);
    if (scaled > 0x30A31) return kMaxVolume;
    if (scaled < 1) return kSilence;
    return clampMb(roundAway(2000.0f * std::log10(gain)));
}

inline f32 mbToLinear(Millibel mb) {
    if (mb <= kSilence) return 0.0f;
    return std::pow(10.0f, f32(mb) / 2000.0f);
}

// log10 for x in (0, 1] (0x5C4BB0, a 512-entry table): 0 from 1 up, -1000 (a sentinel that
// ends up as silence) at or below 0.0076314984.
inline f32 log10Table(f32 x) {
    if (x >= 1.0f) return 0.0f;
    if (x <= 0.0076314984f) return -1000.0f;
    return std::log10(x);
}

}  // namespace snd
