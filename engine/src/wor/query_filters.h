#pragma once

#include <vector>

#include "core/types.h"

namespace obj {
class GameObject;
class Modifier;
}  // namespace obj

// The world's query filters (the world's +0x6958 context, JD4's ViD::AddFilter / ClearFilter): what
// the scripts and the gamecode queue for the next zone or ray query (SCR_AddFilter), which that
// query tests the objects and modifiers it finds against, then clears. Filters are 5 dwords (an id,
// its type in the low 16 bits, and up to four values), kept in one list per type (0 objects, 1
// modifiers, up to 4; 16 each).
namespace wor {

class QueryFilters {
public:
    // 0x63C7C0: a filter added to its type's list (a type of 5 or more is dropped)
    void add(u32 id, u32 a, u32 b, u32 c, u32 d);
    // 0x63C8C0: every list emptied
    void clear();
    // 0x63CDB0: the object passes the object filters (type 0). [I] Not implemented: an object passes
    // them (none of the gamecode's queries queues one yet; one queued is logged once).
    bool objectPasses(const obj::GameObject& object) const;
    // 0x63CBF0: the modifier passes the modifier filters (type 1): 0x10001 of class a, 0x20001 of
    // class a or b, 0x30001 a, b or c, 0x40001 a, b, c or d, 0x90001 of ID a (its mu16_ID, +0x14);
    // 0x50001 of class a and its vt+0x2C(b, c, d) [I: not traced; it passes on the class alone].
    bool modifierPasses(const obj::Modifier& modifier) const;

private:
    struct Filter {
        u32 id = 0, a = 0, b = 0, c = 0, d = 0;
    };
    std::vector<Filter> lists_[5];
};

// The current world's context (its +0x6958), which SCR_AddFilter fills and the zone queries read.
QueryFilters& queryFilters();

}  // namespace wor
