#include "core/random.h"

namespace core {

// 0xB75A30
RandomTable::RandomTable() {
    Rand17 r;
    for (f32& v : values) v = r.next();
}

RandomTable& randomTable() {
    static RandomTable table;
    return table;
}

}  // namespace core
