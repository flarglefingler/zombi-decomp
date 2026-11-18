#pragma once

#include <bit>

#include "Gear/Types.h"

// Random: the engine's shared random number sources, each one the exe's, with its addresses (a hub header of Gear).
//  - Rand17: the 17-bit generator MTH draws from (DAT_00D91CC0), and RandomTable, the 2,048 floats filled from it once
//    at start (DAT_00DB9360) that the particles, the film grain and the sounds read.
//  - Rand16x4: the four-lane 16-bit generator of the particle spawner and the shape sprite generator (DAT_00D91CB0).
//  - CrtRand: the C runtime's rand() of the game thread (MSVCR110's), with the draws the exe makes before game code.
//  - randomTable, rand17, rand16x4, crtRand: the engine's one instance of each.
// Was: random.h / random.cpp, crt_rand.h. Specified by docs/deviations.md T335 (the C runtime's sequence).

namespace Gear {

// The engine's shared random numbers (MTH): a 17-bit generator and a table of 2,048 floats
// filled from it once at start.
// The generator (DAT_00D91CC0, 42 in .data; stepped by the table fill, the post noise texture
// 0x51FD50, the particles 0x4E1160, MTH_IntRand, NET_NextRandom and others; nothing reseeds it):
// s = (s * 0xF25 + 0x7385) & 0x1FFFF, then (s >> 8) ^ s.
struct Rand17 {
    u32 state = 42;

    u32 step() {
        state = (state * 0xF25 + 0x7385) & 0x1FFFF;
        return (state >> 8) ^ state;
    }

    // As the table fill scales it, into [0, 1] (0x4E1160 scales by 1 / 131072 instead).
    f32 next() { return f32(i32(step())) / 131071.0f; }
};

// The table (DAT_00DB9360): 2,048 draws of the generator from its initial state, made once by
// 0xB75A30, the last step of 0xB89390, which is the first call of the engine's early init
// 0x6073D0 (called by the start-up 0x45B830 before the renderer exists). Nothing else writes it.
// Readers take entry `cursor & 0x7FF` and move the shared cursor on (DAT_00DBB360, in .bss, so 0
// at start): particles, the film grain, sounds, the shaft mesh (0x4C6190) and others, so a
// reader's values depend on every read before it.
struct RandomTable {
    f32 values[2048];
    u32 cursor = 0;

    RandomTable();

    f32 next() { return values[cursor++ & 0x7FF]; }
};

// The four-lane 16-bit generator (state DAT_00D91CB0, 0x2A, 0x77, 0x841, 0xFFFF in .data; its
// constants DAT_00D91CA0: the scale 1 / 65535, the multiplier 0xF1, the increment 0x7CD and the
// mask 0xFFFF, splatted): each lane s = (s * 0xF1 + 0x7CD) & 0xFFFF (pmullw, paddd, pand). The
// readers turn a lane into a float and multiply it by their range already scaled by scale()
// (cvtdq2ps, then mulps by range * scale). Its readers are the particles' spawn (0x4E60A0, two
// steps per particle) and the shape sprite generator (0xC16A30, two per sprite); nothing
// reseeds it.
struct Rand16x4 {
    static constexpr u32 kScaleBits = 0x37800080u;  // DAT_00D91CA0's first lane, 1 / 65535
    u32 state[4] = {0x2A, 0x77, 0x841, 0xFFFF};

    // One step of every lane, the new lanes in `state`
    void step() {
        for (u32& s : state) s = ((s * 0xF1u) + 0x7CDu) & 0xFFFFu;
    }

    static f32 scale() { return std::bit_cast<f32>(kScaleBits); }
};

// The engine's one table, filled on first use.
RandomTable& randomTable();

// The engine's one four-lane generator.
Rand16x4& rand16x4();

// The engine's one generator. The table is filled from it first, as at the original's start, so
// the first draw a caller gets is the 2,049th from the initial state.
Rand17& rand17();

// The C runtime's rand() for the game thread (MSVCR110's, imported by the exe and the DLL): holdrand
// × 214013 + 2531011 and bits 16..30 of the new value. Its state is the calling thread's and starts
// at 1 (_initptd), so every caller on the game thread draws from one sequence.
struct CrtRand {
    u32 holdrand = 1;

    i32 next() {
        holdrand = holdrand * 214013u + 2531011u;
        return i32((holdrand >> 16) & 0x7FFF);
    }
};

// The engine's one (engine.exe's image; the gamecode reaches it through msvcr110::Interface). Made
// with the draws the exe makes before any game code runs: the post chain's glitch effect
// (0x520DF0, made by 0x4B8170 when the display's view is created at the start, 0x45B830 ->
// 0x478140 -> 0x4832c0 -> 0x484060) fills a table of 0x24C2 words with rand(); the effect's later
// draws (0x521110, 0x520FA0) run only while that effect is on (mask bit 10: no shipped setting) and
// the nav modifiers' ids (0x76C080) come from the loader thread's own state or from copies no
// campaign object makes (docs/deviations.md T335).
CrtRand& crtRand();

}  // namespace Gear
