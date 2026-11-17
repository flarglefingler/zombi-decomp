#pragma once

#include <algorithm>
#include <cmath>

#include "Gear/Types.h"

// The unit of SLib's volumes and the conversions around it. Volumes in SLib are integer millibels (mB = 100 x dB =
// 2000 x log10(gain)), clamped to [-10000, +600]; -10000 means silence. Everything is added in mB and only
// converted to a linear gain at the voice, like the original, so the formulas can be ported one to one.
//   Millibel, kSilence, kMaxVolume, clampMb   the unit and its limits
//   roundAway                                 the exe's float -> integer rounding
//   mbToLinear                                mB -> linear gain (inline)
//   linearToMb, log10Table                    the exe's table conversions (Volume.cpp)
// Was: volume.h (and GainTables.cpp, now Volume.cpp, for the two table functions).
namespace LyN::Sound {

using Millibel = i32;

constexpr Millibel kSilence = -10000;  // the floor every SLib volume clamps to
constexpr Millibel kMaxVolume = 600;

inline Millibel clampMb(i64 mb) { return Millibel(std::clamp<i64>(mb, kSilence, kMaxVolume)); }

// Round half away from zero, as the exe does before every float -> mB conversion
// ("if (f <= 0) f -= 0.5 else f += 0.5", then truncate).
inline i32 roundAway(f32 value) { return i32(value <= 0 ? value - 0.5f : value + 0.5f); }

// Linear gain -> mB (0x5C2C30, gain_tables.cpp, now Volume.cpp): the exe interpolates a table of 256 steps of
// 1 / 128 of 2000 x log10(g) (in thousandths of a millibel); a gain that rounds to less than 1e-5 is silence, one
// of 1.99218 or more is +600.
Millibel linearToMb(f32 gain);

inline f32 mbToLinear(Millibel mb) {
    if (mb <= kSilence) return 0.0f;

    return std::pow(10.0f, f32(mb) / 2000.0f);
}

// log10 for x in (0, 1] (0x5C4BB0, gain_tables.cpp, now Volume.cpp): the interpolation of a 512-entry table, 0 from 1
// up, -1000 (a sentinel that ends up as silence) at or below 0.0076314984.
f32 log10Table(f32 x);

}  // namespace LyN::Sound
