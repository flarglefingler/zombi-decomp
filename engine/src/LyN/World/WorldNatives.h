#pragma once

#include <vector>

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Gear/Types.h"

// WorldNatives (header): the WOR_* natives of the AI function table the game flow calls, and the world's query
// filters.
//   natives        the world's pause, unpause and reinit, the world-modifier queries, the object lists, and the
//                  script wrappers (scrRegister); they act on the world set with nativesSet.
//   QueryFilters   the filters the scripts and the gamecode queue for the next zone or ray query (SCR_AddFilter).
// Was: natives.h / natives.cpp (the natives), query_filters.h / query_filters.cpp (QueryFilters).
// Docs: docs/gameplay/flow/scripts.md (the WOR_* wrappers), docs/engine.md (the World and Script modules),
// docs/deviations.md T22 and T26.

// Own forward declaration first, then the foreign ones, then the code block.
namespace LyN::World {
class Objects;
}  // namespace LyN::World
namespace LyN::Script {
class Registry;
}  // namespace LyN::Script
namespace LyN::Objects {
class GameObject;
class Modifier;
}  // namespace LyN::Objects

namespace LyN::World {

// The WOR_* natives of the AI function table (Abi/AiFunctionTable.h) the game flow calls: the
// world's pause and its reinit. Like the exe's, they act on the world (PTR_DAT_00D32724): the
// engine's (World/Objects.h), set when it's made; without one they do nothing.
void nativesSet(Objects* world);
Objects* nativesWorld();

// 1788, 0x6C9820 -> 0x602340: update an actor's sectors and the world's active counts.
i64 ViD_SectoUpdateApply(const Gear::Vec3* position, i64 max, i64 unused, u32* previous, i64 previousCount);

// 0x6B3060: the world's pause of level `level` (0 or 1), now when `now` or `flag` (its third and
// fourth arguments), else at the end of the world's frame (+0x7608 = level + 1); the deferred
// unpause (+0x760C) dropped. The second argument isn't read.
void WOR_PauseApply(i64 level, i64 unused, i64 now, i64 flag);

// 0x6B3970: the unpause, as WOR_PauseApply
void WOR_UnPauseApply(i64 level, i64 unused, i64 now, i64 flag);

// 0x6B3650: the world's reinit asked for (+0x7600), done at the end of the world's frame
void WOR_Reinit();

// 0x6B3160: the pause of level 0 (0, 0) or 1 (1, 0); false for anything else
i64 WOR_PauseIsActive(i64 level, i64 second);

// 1812, 0x755970 -> 0x6CC350: the worlds' own modifier of that class (the integer's low 16 bits)
// and ID, null for none (wor::Objects::worldModifierById)
MDF* WOR_MDFGetByID(i64 type, i64 id);

// 1798, 0x6B25F0: the world table's count (PTR_DAT_00D32724 +0x10; wor::Objects::worldCount)
i64 WOR_CountGet();

// 1813, 0x755AB0 -> 0x6A2980: world `world`'s Nth own modifier of that class (the integer's low 16
// bits), null for none (wor::Objects::worldModifierAt)
MDF* WOR_MDFGetByIndex(i64 world, i64 type, i64 index);

// 0x6CEFA0 (an OBJ_ native on the world): the world's object of that key (DAT_00DB9258 vt+0x28), null
// when it has none. [I] The level's objects are the scene's until named (docs/deviations.md T22): one
// the level placed is taken into the world now (wor::Objects::levelObject without the model)
OBJ* OBJ_IsLoaded(i64 key);
OBJ* LST_ObjectGet(i64 list, i64 world, i64 index, i64 flags);  // 616, 0x6CC520
i64 LST_ObjectNbGet(i64 list, i64 world);                       // 617, 0x6CC5F0

// WOR_GetMdfWorScript, WOR_MDFGetByID and WOR_PauseIsActive's stack wrappers, which 0xB7E6E0
// registers for the scripts (the ...FFFF words); they act on the script's world
// (scr::Environment), not on nativesWorld
void scrRegister(LyN::Script::Registry& registry);

// The world's query filters (the world's +0x6958 context, JD4's ViD::AddFilter / ClearFilter): what
// the scripts and the gamecode queue for the next zone or ray query (SCR_AddFilter), which that
// query tests the objects and modifiers it finds against, then clears. Filters are 5 dwords (an id,
// its type in the low 16 bits, and up to four values), kept in one list per type (0 objects, 1
// modifiers, up to 4; 16 each).
class QueryFilters {
public:
    // 0x63C7C0: a filter added to its type's list (a type of 5 or more is dropped)
    void add(u32 id, u32 a, u32 b, u32 c, u32 d);

    // 0x63C8C0: every list emptied
    void clear();

    // 0x63CDB0: the object passes the object filters (type 0): 0x10000 to 0x40000 it has a modifier of
    // class a (a or b; a, b or c; a, b, c or d), 0x50000 / 0x60000 its custom bits, 0x70000 / 0x80000
    // its run-time and control flags, 0x90000 to 0xC0000 it is not one of the objects a..d, 0xD0000 to
    // 0x100000 it doesn't have all of the classes a..d. The gamecode queues 0x10000, 0x90000 and
    // 0xA0000 (the strike's zone, the mines').
    bool objectPasses(const LyN::Objects::GameObject& object) const;

    // 0x63CBF0: the modifier passes the modifier filters (type 1): 0x10001 of class a, 0x20001 of
    // class a or b, 0x30001 a, b or c, 0x40001 a, b, c or d, 0x90001 of ID a (its mu16_ID, +0x14);
    // 0x50001 of class a and its vt+0x2C(b, c, d) [I: not traced; it passes on the class alone].
    bool modifierPasses(const LyN::Objects::Modifier& modifier) const;

private:
    // One filter: its id (type in the low 16 bits) and its four values
    struct Filter {
        u32 id = 0;
        u32 a = 0;
        u32 b = 0;
        u32 c = 0;
        u32 d = 0;
    };

    static constexpr u32 kTypeCount = 5;  // the filter types of 0x63C7C0: 0 objects, 1 modifiers, up to 4

    std::vector<Filter> lists_[kTypeCount];
};

// The current world's context (its +0x6958), which SCR_AddFilter fills and the zone queries read.
QueryFilters& queryFilters();

}  // namespace LyN::World
