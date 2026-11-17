#include "Rabbids/UserInterface/StringStruct.h"

#include "Rabbids/Library/Library.h"
#include "Rabbids/Reflection/Reflection.h"

namespace Rabbids {

StringStruct::StringStruct(const reflx::View& values, const char* name) {
    // A struct field (or a one-element array of it, as the obstacle's texts are stored)
    reflx::View v = values.structField(name);
    if (!v.valid() && values.arraySize(name) > 0) v = values.element(name, 0);
    Tuning t(v, name);
    owner = t.key("m_String_TxtOwner");
    txtRank = t.i("m_String_TxtRank");
    txdRank = t.i("m_String_TxdRank");
    subRank = t.i("m_String_TxdSubRank");
}

std::string StringStruct::text() const {
    // 0x10010D10
    if (!owner) return {};
    return textOf(g_ai_EngineInterface->objectGet(owner), txtRank, txdRank, subRank);
}

std::string StringStruct::textOf(OBJ* o, i32 txtRank, i32 txdRank, i32 subRank) {
    // 0x10010D10
    if (!o) return {};
    MDF* txt = g_AIFunctionTable->OBJ_MDFGet(o, 8, 0);
    if (!txt || !g_TeXTs_DialogSDK_Interface) return {};
    if (txdRank == -1) return "MISSING OASIS ID";
    const char* s = g_TeXTs_DialogSDK_Interface->lineGet(txt, txtRank, txdRank, subRank);

    return s ? s : "";
}

u32 StringStruct::user0() const {
    // 0x10010C50: vt+0x20, then vt+0x30 (vt+0x2C with a sub-entry) when the rank isn't −1, then
    // vt+0x3C. [I] With a rank of −1 the exe asks vt+0x3C of the file's iterator as vt+0x20 left
    // it; taken as no entry
    if (!owner) return 0;
    OBJ* o = g_ai_EngineInterface->objectGet(owner);
    if (!o) return 0;
    MDF* txt = g_AIFunctionTable->OBJ_MDFGet(o, 8, 0);
    if (!txt || !g_TeXTs_DialogSDK_Interface) return 0;
    if (txdRank == -1) return 0xFFFFFFFFu;

    return g_TeXTs_DialogSDK_Interface->entryUser0Get(txt, txtRank, txdRank, subRank);
}

}  // namespace Rabbids
