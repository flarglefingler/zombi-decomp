#include "wor/query_filters.h"

#include "core/log.h"
#include "obj/modifier.h"

namespace wor {

void QueryFilters::add(u32 id, u32 a, u32 b, u32 c, u32 d) {
    // 0x63C7C0 (a list holds 16 filters, 0x140 bytes: [I] a 17th would write into the next list in the exe)
    const u32 type = id & 0xFFFF;
    if (type < 5) lists_[type].push_back({id, a, b, c, d});
}

void QueryFilters::clear() {
    // 0x63C8C0 (and DAT_00DAC49C = 0, a filter context's other user: not mirrored)
    for (auto& l : lists_) l.clear();
}

bool QueryFilters::objectPasses(const obj::GameObject&) const {
    if (!lists_[0].empty()) {
        static bool logged = false;
        if (!logged) LOG_WARN("query filters: object filter %X not implemented (it passes)", lists_[0].front().id);
        logged = true;
    }
    return true;
}

bool QueryFilters::modifierPasses(const obj::Modifier& m) const {
    // 0x63CBF0: the modifier's class (+0x10) and ID (+0x14, a u16) against each modifier filter
    const u32 cls = m.type();
    for (const Filter& f : lists_[1]) {
        switch (f.id) {
            case 0x10001:
                if (cls != f.a) return false;
                break;
            case 0x20001:
                if (cls != f.b && cls != f.a) return false;
                break;
            case 0x30001:
                if (cls != f.c && cls != f.b && cls != f.a) return false;
                break;
            case 0x40001:
                if (cls != f.d && cls != f.c && cls != f.b && cls != f.a) return false;
                break;
            case 0x50001:
                // (and the modifier's vt+0x2C(b, c, d): [I] not traced, passes)
                if (cls != f.a) return false;
                break;
            case 0x90001:
                if (u32(u16(m.id())) != f.a) return false;
                break;
            default: break;
        }
    }
    return true;
}

QueryFilters& queryFilters() {
    static QueryFilters filters;
    return filters;
}

}  // namespace wor
