#include "Gear/Math/Random.h"

// The engine's one instance of each random source, made on first use (the generators themselves are in Random.h).
// Was: random.cpp.

namespace Gear {

namespace {

// The words of the glitch effect's table, drawn from rand() by the exe before any game code runs (0x520DF0)
constexpr int kGlitchTableWordCount = 0x24C2;

Rand17 generator;  // DAT_00D91CC0

}  // namespace

// 0xB75A30
RandomTable::RandomTable() {
    for (f32& value : values) {
        value = generator.next();
    }
}

RandomTable& randomTable() {
    static RandomTable table;
    return table;
}

Rand17& rand17() {
    randomTable();
    return generator;
}

CrtRand& crtRand() {
    static CrtRand state = [] {
        CrtRand sequence;  // _holdrand 1

        // 0x520DF0's table of rand() words
        for (int i = 0; i < kGlitchTableWordCount; i++) {
            sequence.next();
        }

        return sequence;
    }();

    return state;
}

Rand16x4& rand16x4() {
    static Rand16x4 lanes;  // DAT_00D91CB0
    return lanes;
}

}  // namespace Gear
