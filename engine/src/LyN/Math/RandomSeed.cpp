#include "Math/RandomSeed.h"

namespace LyN::Math {

RandomSeed::RandomSeed() {
    // 0xB928A0
    seed(1);
    generate();
}

void RandomSeed::seed(u32 s) {
    // 0xB92C10
    state_[0] = s;
    index_ = 0;
    for (u32 i = 1; i < 624; i++) {
        const u32 p = state_[i - 1];
        state_[i] = (p >> 30 ^ p) * 0x6C078965u + i;
    }
}

void RandomSeed::generate() {
    // 0xB92A20
    for (u32 i = 0; i < 624; i++) {
        const u32 y = (state_[i] & 0x80000000u) + (state_[(i + 1) % 624] & 0x7FFFFFFFu);
        state_[i] = y >> 1 ^ state_[(i + 397) % 624];
        if (y % 2 == 1) state_[i] ^= 0x9908B0DFu;
    }
}

u32 RandomSeed::next() {
    // 0xB92990
    if (index_ == 0) generate();
    u32 y = state_[index_];
    y = u32(i32(y) >> 11) ^ y;
    y = (y << 7 & 0x9D2C5680u) ^ y;
    y = (y << 15 & 0xEFC60000u) ^ y;
    index_ = (index_ + 1) % 624;

    return u32(i32(y) >> 18) ^ y;
}

i32 RandomSeed::range(i32 min, i32 max) {
    // 0xB92B70
    const u32 v = next();
    return i32(v % u32(max - min) + u32(min));
}

f32 RandomSeed::floatRange(f32 min, f32 max) {
    // 0xB92940 converts the unsigned word through a double, rounds it to f32,
    // then multiplies by 2^-32 and 2. 0xB92B30 uses that result as its factor.
    f32 factor = f32(double(next()));
    factor *= 0x1p-32f;
    factor *= 2.0f;

    return factor * (max - min) + min;
}

RandomSeed& randomSeed() {
    static RandomSeed s;  // DAT_00D91EB8
    return s;
}

i64 MTH_IntRandSeed(i64 min, i64 max) { return randomSeed().range(i32(min), i32(max)); }

void MTH_RandSeedSet(i64 seed) { randomSeed().seed(u32(seed)); }

}  // namespace LyN::Math
