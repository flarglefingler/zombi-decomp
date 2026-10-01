#include "rabbids/string_struct.h"

#include "rabbids/interfaces.h"
#include "rabbids/tuning.h"

namespace rabbids {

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
    zd_OBJ* o = g_ai_EngineInterface->zd_ObjectGet(owner);
    if (!o) return {};
    zd_MDF* txt = g_AIFunctionTable->OBJ_MDFGet(o, 8, 0);
    if (!txt || !g_TeXTs_DialogSDK_Interface) return {};
    if (txdRank == -1) return "MISSING OASIS ID";
    const char* s = g_TeXTs_DialogSDK_Interface->zd_LineGet(txt, txtRank, txdRank, subRank);
    return s ? s : "";
}

}  // namespace rabbids
