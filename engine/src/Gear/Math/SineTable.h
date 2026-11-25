#pragma once

#include "Gear/Types.h"

// SineTable: the engine's table of 1,024 sines (DAT_00DBB398), which the particles' spawn reads for every angle it
// turns into a direction: a circle is 1,024 steps, an angle is rounded to one and its cosine is the entry a quarter turn
// on. Made once at the start (0xB89390, the loop at 0xB89444: entry i is sinf(i x 0.0061359233)); read by the particle
// spawn (0x4E4700 and the cone of 0x4E4B10) and by 0x52CBF0 / 0x52F440.
// [I] the last bit of each entry: the exe's sinf is the C runtime's (__libm_sse2_sinf), the table here is the host's.
// Specified by docs/formats/vfx.md (The spawn's flags, speed types and orientations).

namespace Gear {

constexpr u32 kSineTableSize = 1024;  // steps in a circle
constexpr u32 kSineQuarterTurn = 256;  // the cosine of entry i is the sine of entry i + 256
constexpr f32 kSineTableStep = 0.0061359233f;  // the angle of one entry (2 pi / 1024), 0xB89390's constant
constexpr f32 kSineTableScale = 162.97466f;  // the entries an angle in radians is worth (1024 / 2 pi), 0x4E4700's

struct SineTable {
    f32 values[kSineTableSize];

    SineTable();

    // The entry an angle given in entries is rounded to (0x4E4700, and the cone of 0x4E4B10, which scales its angles
    // itself): half an entry further from zero, cut to an integer; a negative one then joins the circle (and the mask
    // of sine and cosine wraps the rest)
    static u32 indexOfSteps(f32 entries) {
        entries = entries <= 0.0f ? entries - 0.5f : entries + 0.5f;
        u32 index = u32(i32(entries));
        if (i32(index) < 0) index += kSineTableSize;

        return index;
    }

    // The entry an angle in radians is rounded to (0x4E4700)
    static u32 indexOf(f32 angle) { return indexOfSteps(angle * kSineTableScale); }

    f32 sine(u32 index) const { return values[index & (kSineTableSize - 1)]; }
    f32 cosine(u32 index) const { return values[(index + kSineQuarterTurn) & (kSineTableSize - 1)]; }
};

// The engine's one table, made on first use.
const SineTable& sineTable();

}  // namespace Gear
