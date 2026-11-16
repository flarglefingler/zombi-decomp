#pragma once

#include <array>

#include "Gear/Types.h"

// mth::RandomSeedInterface (DAT_00D91EB8, made with the engine's other interfaces by 0x607F40 and
// handed to the gamecode under that name; vtable 0xD0FE0C, constructor 0xB928A0): a Mersenne
// Twister of 624 words whose tempering shifts right arithmetically (SAR 11 and 18, where the
// reference algorithm shifts logically). MTH_IntRandSeed, MTH_FloatRandSeed and MTH_RandSeedSet
// are the AI natives over it; the horde's spawn points (rabbids::AI_Horde,
// docs/gameplay/zombies.md 3.4) draw from it. The AI director's start (0x1029F3C0, the AI manager's
// init) reseeds it with MTH_IntRand(0, 100000) through MTH_RandSeedSet
// (Rabbids/Zombies/Horde/ai_director.h).
namespace LyN::Math {

class RandomSeed {
public:
    // 0xB928A0: seeded with 1 (0xB92C10), then a first generation (0xB92A20)
    RandomSeed();

    // 0xB92C10: state[0] = s, then state[i] = (state[i − 1] ^ state[i − 1] >> 30) × 0x6C078965 + i;
    // the index 0
    void seed(u32 s);

    // 0xB92990: a new generation when the index is 0 (so the first value comes from a second
    // generation); the word at the index tempered (y ^= y >> 11 arithmetic, y ^= (y << 7) &
    // 0x9D2C5680, y ^= (y << 15) & 0xEFC60000, y ^= y >> 18 arithmetic); the index on, modulo 624
    u32 next();

    // vt+0x2C (0xB92B70): next() modulo (max − min) as unsigned, plus min (max − min of 0 divides
    // by zero in the exe; no caller passes it)
    i32 range(i32 min, i32 max);

    // vt+0x30 (0xB92B30): the seeded float range uses 0xB92940's
    // single-precision conversion of the next word, scaled twice.
    f32 floatRange(f32 min, f32 max);

private:
    // 0xB92A20: every word from its own top bit and its successor's low 31 bits, shifted right by
    // one, XOR the word 397 on (and 0x9908B0DF when the sum is odd)
    void generate();

    u32 index_ = 0;                  // +4
    std::array<u32, 624> state_{};   // +8
};

// DAT_00D91EB8
RandomSeed& randomSeed();

// 782, 0x651750: the generator's vt+0x2C with the low words of the AI's 64-bit min and max
i64 MTH_IntRandSeed(i64 min, i64 max);

// 805, 0x652630: the generator's vt+0x10 (0xB92C10, seed()) with the AI's 64-bit argument's low word
void MTH_RandSeedSet(i64 seed);

}  // namespace LyN::Math
