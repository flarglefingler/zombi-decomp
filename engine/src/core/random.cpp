#include "core/random.h"

namespace core {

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

}  // namespace core
