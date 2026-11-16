#pragma once

#include "Abi/Handles.h"
#include "Gear/Math/Math.h"
#include "Gear/Core/Types.h"

// The WOR_* natives of the AI function table (Abi/AiFunctionTable.h) the game flow calls: the
// world's pause and its reinit. Like the exe's, they act on the world (PTR_DAT_00D32724): the
// engine's (World/Objects.h), set when it's made; without one they do nothing.
namespace LyN::Script {
class Registry;
}

namespace LyN::World {

class Objects;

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
OBJ* LST_ObjectGet(i64 list, i64 world, i64 index, i64 flags); // 616, 0x6CC520
i64 LST_ObjectNbGet(i64 list, i64 world);  // 617, 0x6CC5F0

// WOR_GetMdfWorScript, WOR_MDFGetByID and WOR_PauseIsActive's stack wrappers, which 0xB7E6E0
// registers for the scripts (the ...FFFF words); they act on the script's world
// (scr::Environment), not on nativesWorld
void scrRegister(LyN::Script::Registry& registry);

}  // namespace LyN::World
