#include "scr/natives.h"

#include "wor/query_filters.h"

namespace scr {

void SCR_AddFilter(i64 filter, i64 a, i64 b, i64 c, i64 d) {
    // 0x667E20 -> 0x63C7C0 on the world's context (the AI's 64-bit values' low words)
    wor::queryFilters().add(u32(filter), u32(a), u32(b), u32(c), u32(d));
}

}  // namespace scr
