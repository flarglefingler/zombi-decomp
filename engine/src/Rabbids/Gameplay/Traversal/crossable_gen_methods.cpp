// rabbids::Crossable_Gen's script methods (registration 0x1014CA40, right after the class): what the
// level scripts do to a navigation link (docs/gameplay/flow/scripts.md 2; docs/gameplay/zombies.md
// 6.2). Each thunk (0x1014B5F0...) calls its body on the instance (+0x1C back to the class).

#include "Rabbids/Gameplay/Traversal/Crossable_Gen.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/Triggers/methods.h"

namespace Rabbids {

bool Crossable_Gen::linkEnableSet(bool on) {
    // 0x1014C6A0 (vt+0x60): without a client id (-1) nothing; else the navigation's link enabled or not
    // (vt+0x20) and its result. m_NavLink_Enable (+0x4E) is not written, so a later rebuild (0x1014BAA0)
    // enables the link by that value again.
    constexpr u64 kNoClient = 0xFFFFFFFFull;
    if (clientId_ == kNoClient || !g_navigation_Interface) return false;

    return g_navigation_Interface->linkEnable(clientId_, on);
}

namespace {
Crossable_Gen* link(ai::Model* instance) { return dynamic_cast<Crossable_Gen*>(instance); }

i32 navLinkEnable(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_NavLinkEnable (0x1014B5F0 -> 0x1014C060) {isEnable}: the SCR stock's word 0, else the
    // trigger's struct (0x1014B4E0); 0 without parameters; else vt+0x60's result
    Crossable_Gen* l = link(instance);
    bool enable = false;
    if (const auto stock = methodStock(p); !stock.empty()) {
        enable = stockWord(stock, 0) != 0;
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        enable = v->boolField("isEnable").value_or(v->i32Field("isEnable").value_or(0) != 0);
    }

    return l && l->linkEnableSet(enable) ? 1 : 0;
}

i32 changeLinkType(ai::Model* instance, const reflx::MethodParams* p) {
    // Exec_ChangeLinkType (0x1014B5C0 -> 0x1014C010) {newType}: the SCR stock's word 0, else the trigger's
    // struct (0x1014B460); 0 without parameters; else m_NavLink_Type (+0x30) set, the link rebuilt (vt+0x58)
    // when it changed; 1
    Crossable_Gen* l = link(instance);
    i32 type = 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        type = i32(stockWord(stock, 0));
    } else {
        const reflx::View* v = methodParams(p);
        if (!v) return 0;
        type = v->i32Field("newType").value_or(0);
    }

    if (l) l->typeSet(type);  // 0x1014BA20
    return 1;
}

// The registration's order (0x1014CA40), of the mirrored ones. [I] Exec_NavLinkEnableSwitch (0x1014B620),
// Exec_SwitchLinkDirection (0x1014B650), Test_IsEnable (0x1014B6B0) and Test_IsDisable (0x1014B680) are
// registered by the DLL too, but no trigger of the data names them
reflx::Method g_methods[] = {
    {"Exec_NavLinkEnable", 0, 0, &navLinkEnable},  // 0x1014B5F0
    {"Exec_ChangeLinkType", 0, 0, &changeLinkType},  // 0x1014B5C0
};
}  // namespace

void Crossable_Gen::methodsRegister() { Rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace Rabbids
