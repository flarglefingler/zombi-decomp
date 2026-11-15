// rabbids::APPMacroMap's script methods (registration 0x10218430): the parameters SetPlaceParam
// {level} (0x10212BC0), SetLinkParam {link} (0x10212B40), NewAreaNotificationParam {m_newArea,
// m_newSubArea} (0x10212AF0). Each setter reads the save manager's 0x101BB530 first (its result
// unused). docs/gameplay/flow/macro_map.md.
#include "rabbids/drc/macro_map/app_macro_map.h"
#include "rabbids/flow/key_by_mission.h"
#include "rabbids/scripts/methods.h"

namespace rabbids {

namespace {
struct Args {
    APPMacroMap* map = nullptr;
    const reflx::View* v = nullptr;
};

Args args(ai::Model* instance, const reflx::zd_MethodParams* p) {
    Args a;
    a.map = dynamic_cast<APPMacroMap*>(instance);
    a.v = a.map ? methodParams(p) : nullptr;
    return a;
}

i32 setCurrentPlace(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_MacroMapSetCurrentPlace (0x10212CE0 -> 0x10213E20): 0x102153B0; 0
    const Args a = args(instance, p);
    if (a.v) a.map->currentPlaceSet(a.v->i32Field("level").value_or(0));
    return 0;
}

i32 setShelter(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_MacroMapSetShelter (0x10212DA0 -> 0x10213F40); 0
    const Args a = args(instance, p);
    if (a.v) a.map->shelterSet(a.v->i32Field("level").value_or(0));
    return 0;
}

i32 setSewer(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_MacroMapSetSewer (0x10212D70 -> 0x10213EE0); 0
    const Args a = args(instance, p);
    if (a.v) a.map->sewerSet(a.v->i32Field("level").value_or(0));
    return 0;
}

i32 setObjective(ai::Model*, const reflx::zd_MethodParams*) {
    // Exec_MacroMapSetObjective (0x10212D40 -> 0x1005D250, the shared "return 0"): nothing
    return 0;
}

i32 setLink(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_MacroMapSetLink (0x10212D10 -> 0x10213E70); 0
    const Args a = args(instance, p);
    if (a.v) a.map->linkSet(a.v->i32Field("link").value_or(0));
    return 0;
}

i32 setNewAreaNotification(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Exec_SetNewAreaNotification (0x10212DD0 -> 0x10213FB0) {m_newArea, m_newSubArea}: the banner; 0
    const Args a = args(instance, p);
    if (a.v) a.map->newAreaShow(zd_EnumValue(*a.v, "m_newArea"), zd_EnumValue(*a.v, "m_newSubArea"));
    return 0;
}

i32 isManholeOpened(ai::Model* instance, const reflx::zd_MethodParams* p) {
    // Test_IsManholeOpened (0x10212E00 -> 0x10215A80) {level} (from the SCR stock, 0xA423B612: its
    // word 0)
    auto* map = dynamic_cast<APPMacroMap*>(instance);
    if (!map) return 0;
    if (const auto stock = methodStock(p); !stock.empty()) return map->manholeOpened(i32(stockWord(stock, 0))) ? 1 : 0;
    const reflx::View* v = methodParams(p);

    return v && map->manholeOpened(v->i32Field("level").value_or(0)) ? 1 : 0;
}

reflx::zd_Method g_methods[] = {
    {"Exec_MacroMapSetCurrentPlace", 0, 0, &setCurrentPlace},
    {"Exec_MacroMapSetShelter", 0, 0, &setShelter},
    {"Exec_MacroMapSetSewer", 0, 0, &setSewer},
    {"Exec_MacroMapSetObjective", 0, 0, &setObjective},
    {"Exec_MacroMapSetLink", 0, 0, &setLink},
    {"Exec_SetNewAreaNotification", 0, 0, &setNewAreaNotification},
    {"Test_IsManholeOpened", 0, 0, &isManholeOpened},
};
}  // namespace

void APPMacroMap::methodsRegister() { rabbids::methodsRegister(kClassName, g_methods); }

}  // namespace rabbids
