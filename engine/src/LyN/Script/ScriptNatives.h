#pragma once

#include <span>
#include <string_view>

#include "Abi/Handles.h"
#include "Gear/Core/Types.h"

namespace LyN::AiNative {
class ClassRegistrator;
}
namespace LyN::Objects {
class GameObject;
}

// The SCR_* natives: the script module's services the gamecode calls through the AI function
// table (Abi/AiFunctionTable.h), and those 0x657520 registers for the scripts, with DBG_Error
// (their stack wrappers: scrRegister, Script/Registry.h).
namespace LyN::Script {

class Registry;

// 1329 (0x667E20 -> 0x63C7C0): a filter (its type in the low 16 bits, < 5; up to 5 dwords) queued
// in the world's query context (+0x6958, World/QueryFilters.h) for the next zone or ray query, which
// clears it (0x63C8C0): ZDE_OverlapSnPBvBvGetAllObj reads them (the RAY_ natives aren't implemented).
void SCR_AddFilter(i64 filter, i64 a, i64 b, i64 c, i64 d);

// 1381 (0x66E120 -> 0x606D50): the object a reference names (OBJ_ObjRefGet), null once it's
// destroyed
OBJ* SCR_ObjRefResolve(OBJRef* ref);

// 0x6688B0: the object's first class-69 AI modifier whose class registered the method (by the
// name's hash, 0x680C20) runs it with the script's raw 0x8C-byte stock (class 0xA423B612); -1 for
// none. The class's own methods (0x6DADA0's base-class search isn't mirrored: scripts.md)
i32 SCR_CallAINativeOperation(LyN::Objects::GameObject& object, const LyN::AiNative::ClassRegistrator& classes,
                              std::string_view name, std::span<u8> stock);

// The four SCR_MainActor slots (DAT_00DA7338..0xDA7344) zeroed, as the world's SCR reinit
// (0x618D10) does
void mainActorsClear();

void scrRegister(Registry& registry);

}  // namespace LyN::Script
