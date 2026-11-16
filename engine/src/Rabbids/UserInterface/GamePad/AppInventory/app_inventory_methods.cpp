// rabbids::AppInventory's script methods (0x101FFF00 registers them after the class): what the
// level scripts ask of the inventory through DRC_AppInventory. docs/gameplay/inventory.md 13.
#include "Rabbids/UserInterface/GamePad/AppInventory/app_inventory.h"

#include "Rabbids/Triggers/methods.h"

namespace rabbids {

namespace {

// Each one is `function(instance, params)` (0x101F2B70...: the instance's body whatever the instance;
// [I] none: 0, the DLL's body would read through a null instance). Its parameters are the trigger's
// struct, decoded once (+0x78); the view stands in (Rabbids/Triggers/methods.h)

i32 isItemInInventory(ai::Model* instance, const reflx::MethodParams* p) {
    // 0x101F2B70 → 0x101FA800 {ItemToCheck +0, QuantityAbove +4, inverse +8}
    // (rabbids::AppInventory::OneParamItemID, 0xD8912FA8, 0x10200670): the count (0x101F6E30) above
    // 0 when QuantityAbove is −1, else above QuantityAbove; inverse flips it. (The data's 48BDD0FE
    // isn't one of the struct's fields.)
    auto* a = dynamic_cast<AppInventory*>(instance);
    const reflx::View* v = methodParams(p);
    if (!a || !v) return 0;
    const i32 item = v->i32Field("ItemToCheck").value_or(0);
    const i32 above = v->i32Field("QuantityAbove").value_or(0);
    const bool inverse = v->boolField("inverse").value_or(false);
    const i32 n = a->countOf(item);
    bool r = above == -1 ? 0 < n : above < n;

    if (inverse) r = !r;
    return r ? 1 : 0;
}

i32 letterOfDeeJustPicked(ai::Model* instance, const reflx::MethodParams*) {
    // 0x101F2BA0 → 0x101FA910: +0x9FC > 0
    auto* a = dynamic_cast<AppInventory*>(instance);
    return a && 0.0f < a->letterTimer() ? 1 : 0;
}

i32 hasWeaponInHand(ai::Model* instance, const reflx::MethodParams* p) {
    // 0x101F2B40 → 0x101FA7A0 {m_Weapon} (0x647302A8, decoded by 0x101F2A60): the equipped slot's
    // type is m_Weapon. (The DLL reads the slots' array at the equipped index whatever it is; [I] an
    // index past the 30 slots, a holster's, is false here.)
    auto* a = dynamic_cast<AppInventory*>(instance);
    const reflx::View* v = methodParams(p);
    if (!a || !v) return 0;
    const i32 weapon = v->i32Field("m_Weapon").value_or(0);
    const i32 e = a->equipped();

    return e != -1 && e < AppInventory::kSlots && a->slot(e).type == weapon ? 1 : 0;
}

i32 hasObjectInHolsters(ai::Model* instance, const reflx::MethodParams* p) {
    // 0x101F2B10 → 0x101FA730 {m_Object} (0x07B5EABD, decoded by 0x101F29E0): a holster holds
    // m_Object (none without holsters)
    auto* a = dynamic_cast<AppInventory*>(instance);
    const reflx::View* v = methodParams(p);
    if (!a || !v) return 0;
    const i32 object = v->i32Field("m_Object").value_or(0);
    for (i32 i = 0; i < a->holsterCount(); i++)
        if (a->holster(i).type == object) return 1;

    return 0;
}

i32 inventorySetNaked(ai::Model* instance, const reflx::MethodParams* p) {
    // 0x101F2AE0 -> 0x101F6480; NakedParam (0x22239986), or SCR's raw stock.
    auto* app = dynamic_cast<AppInventory*>(instance);
    if (!app) return 0;
    if (const auto stock = methodStock(p); !stock.empty()) {
        app->setNaked(stockWord(stock, 0) != 0, stockObject(stock, 0x28));
    } else {
        const reflx::View* view = methodParams(p);
        if (!view) return 0;
        app->setNaked(view->boolField("isNaked").value_or(false), paramObject(*view, "loot"));
    }

    return 1;
}

reflx::Method g_methods[] = {
    {"Exec_InventorySetNaked", 0, 0, &inventorySetNaked},          {"Test_IsItemInInventory", 0, 0, &isItemInInventory},
    {"Test_LetterOfDee_JustPicked", 0, 0, &letterOfDeeJustPicked}, {"Test_HasWeaponInHand", 0, 0, &hasWeaponInHand},
    {"Test_HasObjectInHolsters", 0, 0, &hasObjectInHolsters},
};

}  // namespace

void AppInventory::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
