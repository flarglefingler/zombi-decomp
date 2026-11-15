#pragma once

#include <bit>

#include "gear/random.h"

// The gamecode's random numbers: the DLL links the base code's generator in, with its own state
// (DAT_1035C010, 0x2A in .data; stepped inline at 185 sites: the actions' variation pick
// 0x10272CB0, the generic-action map 0x100D14C0, the category's random child 0x100865C0, the
// characters manager's family pick 0x102BCAB0, 0x10046D90's ranges...), and a table of 2,048 floats
// of it (DAT_10397CA0, read at a shared cursor DAT_10399CA0: the steering's init 0x102827D0, the
// weighted picks 0x102C78B0 / 0x102C6850, the shape pick 0x1027B110...). Nothing reseeds them.
namespace rabbids {

extern core::Rand17 g_zd_Random;  // DAT_1035C010

// DAT_10397CA0 and its cursor DAT_10399CA0 (in .bss: 0 at start)
struct zd_RandomTable {
    f32 values[2048] = {};
    u32 cursor = 0;

    // 0x102FDE30: 2,048 steps of the generator, each (s >> 8 ^ s) as a float times 1 / 131071
    // (the constant 0x37000040, mulss). rabbids_Library_start calls it, then 0x102FDE80, which
    // calls it again at its end: the table holds the second fill, the generator 4,096 steps on.
    void fill(core::Rand17& r) {
        const f32 k = std::bit_cast<f32>(0x37000040u);
        for (f32& v : values) v = f32(i32(r.step())) * k;
    }

    // An entry, the cursor moved on (DAT_10397CA0[DAT_10399CA0++ & 0x7FF])
    f32 next() { return values[cursor++ & 0x7FF]; }
};

extern zd_RandomTable g_zd_RandomTable;

// 0x10046D90(a, b): a + the generator's next value modulo |b − a|
inline i32 zd_RandomRange(i32 a, i32 b) {
    const i32 n = b - a;
    return i32(g_zd_Random.step()) % (n < 0 ? -n : n) + a;
}

}  // namespace rabbids
