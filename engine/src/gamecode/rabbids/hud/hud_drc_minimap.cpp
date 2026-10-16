// The HUD's GamePad part's minimap: its icons and the floors' indicator on HUD_MENU_COMMANDER (FIRe's
// player 7) (docs/gameplay/minimap.md 4).
#include <string>

#include "rabbids/hud/hud_drc.h"
#include "rabbids/hud/hud_element.h"
#include "rabbids/interfaces.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 7;

void event(const char* name, std::initializer_list<std::string> values) {
    if (!g_FIRe_FIRe_Interface) return;
    std::vector<const char*> args;
    for (const std::string& v : values) args.push_back(v.c_str());
    g_FIRe_FIRe_Interface->zd_EventCall(kPlayer, name, u16(args.size()), args.data());
}

std::string d(i32 v) { return std::to_string(v); }  // "%d" (DAT_10319260)

std::unique_ptr<zd_HudElement> added(const char* event_, const std::string& name) {
    event(event_, {name});
    return std::make_unique<zd_HudElement>(name, kPlayer);  // 0x101252B0
}

}  // namespace

std::unique_ptr<zd_HudElement> zd_HudDrc::itemAdd(u32 index) {
    // 0x10129E40
    return added("AddMiniMapItemEvent", "miniMap_" + std::to_string(index));
}

std::unique_ptr<zd_HudElement> zd_HudDrc::objectiveAdd(u32 index, bool arrow) {
    // 0x10129EB0
    return added("AddMiniMapObjectiveEvent", (arrow ? "miniMapObjArrow_" : "miniMapObj_") + std::to_string(index));
}

std::unique_ptr<zd_HudElement> zd_HudDrc::dangerAdd(u32 index) {
    // 0x10129DD0
    return added("AddMiniMapObjectiveEvent", "miniMapDanger_" + std::to_string(index));
}

void zd_HudDrc::itemRemove(u32 index) {
    // 0x1012AE60
    event("RemoveMiniMapItemEvent", {"miniMap_" + std::to_string(index)});
}

void zd_HudDrc::objectiveRemove(u32 index, bool arrow) {
    // 0x1012AEB0
    event("RemoveMiniMapObjectiveEvent", {(arrow ? "miniMapObjArrow_" : "miniMapObj_") + std::to_string(index)});
}

void zd_HudDrc::dangerRemove(u32 index) {
    // 0x1012AE10
    event("RemoveMiniMapObjectiveEvent", {"miniMapDanger_" + std::to_string(index)});
}

void zd_HudDrc::popupDisplay(bool shown, const std::string& a, i32 b, const std::string& c, i32 dd,
                             const std::string& e, i32 f, const std::string& g, i32 h, const std::string& i, i32 j) {
    // 0x1012A140: the numbers as "%d" in their order with the texts between
    event("DisplayPopUpMinimapEvent", {d(shown ? 1 : 0), a, d(b), c, d(dd), e, d(f), g, d(h), i, d(j)});
}

void zd_HudDrc::floorsSet(i32 count, i32 rank, i32 rank2, const std::vector<i32>& ids) {
    // 0x1012A240: the count, the ranks + 1, the list's first six
    auto id = [&](size_t k) { return d(k < ids.size() ? ids[k] : 0); };
    event("setZMinimapEvent", {d(count), d(rank + 1), d(rank2 + 1), id(0), id(1), id(2), id(3), id(4), id(5)});
}

void zd_HudDrc::floorObjectiveSet(i32 rank, i32 mark) {
    // 0x1012A3A0
    event("setZMinimapObjectiveEvent", {d(rank + 1), d(mark)});
}

void zd_HudDrc::floorsReset() {
    // 0x1012A920
    event("setZMinimapEvent", {d(7), d(1), d(7), d(1), d(1), d(1), d(1), d(1), d(1)});
    for (i32 floor = 1; floor <= 6; floor++) event("setZMinimapObjectiveEvent", {d(floor), d(0)});
}

void zd_HudDrc::start() {
    // 0x1012C310: (0x10128490, 0x10127FB0: [I] not mirrored) the elements made in its order, +0x28 shown
    for (size_t slot : {0, 2, 1, 3, 4, 5, 6, 7, 16, 8}) elements_[slot]->elementCreate();  // vt+0x14
    elements_[8]->visibleSet(true);  // (the inline 0x10098A80(1))
    for (size_t slot : {9, 10, 12, 11, 13, 14, 15, 17, 18}) elements_[slot]->elementCreate();
}

void zd_HudDrc::update(f32 dt) {
    // 0x10130975
    for (size_t slot : {0, 6, 7, 16, 2, 1, 3, 4, 5}) elements_[slot]->update(dt);  // vt+0x10
}

}  // namespace rabbids
