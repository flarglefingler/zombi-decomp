#pragma once

#include "core/types.h"

// The engine's shared random numbers (MTH): a 17-bit generator and a table of 2,048 floats
// filled from it once at start.
namespace core {

// The generator (DAT_00D91CC0, 42 in .data; stepped by the particles 0x4E1160, MTH_IntRand,
// NET_NextRandom and others): s = (s * 0xF25 + 0x7385) & 0x1FFFF, then (s >> 8) ^ s, here as the
// table fill scales it, / 131071 into [0, 1] (0x4E1160 scales by 1 / 131072 instead).
struct Rand17 {
    u32 state = 42;
    f32 next() {
        state = (state * 0xF25 + 0x7385) & 0x1FFFF;
        return f32(i32((state >> 8) ^ state)) / 131071.0f;
    }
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

// The engine's one table.
RandomTable& randomTable();

}  // namespace core
