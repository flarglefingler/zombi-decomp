#include "Gear/Math/SineTable.h"

#include <cmath>

// The engine's one sine table, made on first use (the table itself is in SineTable.h).

namespace Gear {

// 0xB89390 (the loop at 0xB89444): entry i is sinf(float(i) x 0.0061359233)
SineTable::SineTable() {
    for (u32 i = 0; i < kSineTableSize; i++) {
        values[i] = std::sin(f32(i) * kSineTableStep);
    }
}

const SineTable& sineTable() {
    static const SineTable table;
    return table;
}

}  // namespace Gear
