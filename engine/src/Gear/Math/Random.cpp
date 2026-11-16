#include "Gear/Math/Random.h"

#include "Gear/Math/CrtRand.h"

namespace Gear {

namespace {
Rand17 generator;  // DAT_00D91CC0
}  // namespace

// 0xB75A30
RandomTable::RandomTable() {
    for (f32& v : values) v = generator.next();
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
        CrtRand s;                                   // _holdrand 1
        for (int i = 0; i < 0x24C2; i++) s.next();  // 0x520DF0's table of rand() words
        return s;
    }();

    return state;
}

Rand16x4& rand16x4() {
    static Rand16x4 lanes;  // DAT_00D91CB0
    return lanes;
}

}  // namespace Gear
