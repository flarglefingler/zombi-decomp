#include "World/QueryFilters.h"

#include "Objects/GameObject.h"
#include "Objects/modifier.h"

namespace LyN::World {

void QueryFilters::add(u32 id, u32 a, u32 b, u32 c, u32 d) {
    // 0x63C7C0 (a list holds 16 filters, 0x140 bytes: [I] a 17th would write into the next list in the exe)
    const u32 type = id & 0xFFFF;
    if (type < 5) lists_[type].push_back({id, a, b, c, d});
}

void QueryFilters::clear() {
    // 0x63C8C0 (and DAT_00DAC49C = 0, a filter context's other user: not mirrored)
    for (auto& l : lists_) l.clear();
}

bool QueryFilters::objectPasses(const LyN::Objects::GameObject& object) const {
    // 0x63CDB0, each object filter in turn (the first that fails ends it). `has(c)` is 0x633D90's
    // lookup of a modifier of class c (c & 0xFFFF) in the object. An object is a 32-bit address in
    // the exe: a filter's object values are its handle's low word here.
    const u32 self = u32(reinterpret_cast<uintptr_t>(static_cast<const OBJ*>(&object)));
    auto has = [&](u32 c) { return object.modifierCount(c & 0xFFFF) != 0; };

    for (const Filter& f : lists_[0]) {
        switch (f.id) {
            case 0x10000:  // has a modifier of class a
                if (!has(f.a)) return false;
                break;
            case 0x20000:  // of class a or b
                if (!has(f.b) && !has(f.a)) return false;
                break;
            case 0x30000:  // a, b or c
                if (!has(f.c) && !has(f.b) && !has(f.a)) return false;
                break;
            case 0x40000:  // a, b, c or d
                if (!has(f.d) && !has(f.c) && !has(f.b) && !has(f.a)) return false;
                break;
            case 0x50000:  // custom bits (+0x20): none of b's, and some of a's unless a is all ones
                if ((object.customBits & f.b) != 0) return false;
                if ((object.customBits & f.a) == 0 && f.a != 0xFFFFFFFFu) return false;
                break;
            case 0x60000:  // custom bits equal a
                if (object.customBits != f.a) return false;
                break;
            case 0x70000:  // run-time flags (+0x18), as 0x50000
                if ((object.flags & f.b) != 0) return false;
                if ((object.flags & f.a) == 0 && f.a != 0xFFFFFFFFu) return false;
                break;
            case 0x80000:  // control flags (+0x14), as 0x50000
                if ((object.control & f.b) != 0) return false;
                if ((object.control & f.a) == 0 && f.a != 0xFFFFFFFFu) return false;
                break;
            case 0x90000:  // left out: the object a ...
                if (self == f.a) return false;
                break;
            case 0xA0000:  // ... a or b
                if (self == f.b || self == f.a) return false;
                break;
            case 0xB0000:  // ... a, b or c
                if (self == f.c || self == f.b || self == f.a) return false;
                break;
            case 0xC0000:  // ... a, b, c or d
                if (self == f.d || self == f.c || self == f.b || self == f.a) return false;
                break;
            case 0xD0000:  // left out when it has a modifier of class a
                if (has(f.a)) return false;
                break;
            case 0xE0000:  // ... of both classes a and b
                if (has(f.b) && has(f.a)) return false;
                break;
            case 0xF0000:  // ... of classes a, b and c
                if (has(f.c) && has(f.b) && has(f.a)) return false;
                break;
            case 0x100000:  // ... of classes a, b, c and d
                if (has(f.d) && has(f.c) && has(f.b) && has(f.a)) return false;
                break;
            default:
                break;
        }
    }

    return true;
}

bool QueryFilters::modifierPasses(const LyN::Objects::Modifier& m) const {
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
            default:
                break;
        }
    }

    return true;
}

QueryFilters& queryFilters() {
    static QueryFilters filters;
    return filters;
}

}  // namespace LyN::World
