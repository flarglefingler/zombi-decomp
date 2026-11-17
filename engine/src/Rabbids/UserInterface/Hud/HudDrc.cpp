#include "Rabbids/UserInterface/Hud/HudDrc.h"

#include <string>

#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"

// HudDrc (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   hud_drc.cpp                    (no class of its own)
//   hud_drc_minimap.cpp            (no class of its own)
//   hud_drc_scanner.cpp            (no class of its own)

namespace Rabbids {

HudDrc::HudDrc(u32 firePlayer) : firePlayer_(firePlayer) {
    // 0x10128A30: the elements (0x101252B0 with the dps id and FIRe's player), in the constructor's
    // order of making: +0x20, +0x24, +0x48, +0x08, +0x0C, +0x10, +0x14, +0x18, +0x1C, +0x28, +0x2C,
    // +0x30, +0x38, +0x34, +0x3C, +0x40, +0x44, +0x4C, +0x50
    struct Made {
        size_t slot;  // (offset − 8) / 4
        const char* dpsId;
        u32 player;
    };

    const Made made[] = {{6, "dps_button_sonar", 7},     {7, "dps_button_sonar_jauge", 7},
                         {16, "dps_minimap_popup", 7},   {0, "dps_sonarWave", 7},
                         {1, "dps_playerArrow", 7},      {2, "dps_player", 7},
                         {3, "dps_healthBar", 2},        {4, "dps_missionRecap", 2},
                         {5, "dps_totoLockpick", 2},     {8, "dps_logInfoMessage_container", 0},
                         {9, "dps_PowerUp_Activate", 0}, {10, "dps_SelectionScreen", 0},
                         {12, "dps_LevelUpButton", 0},   {11, "dps_ConfirmButton", 0},
                         {13, "dps_XPBar", 0},           {14, "dps_levelNr_zombie", 0},
                         {15, "dps_text_level", 0},      {17, "dps_drc_speedUp", 0},
                         {18, "dps_ordering", 0}};

    for (const Made& m : made) elements_[m.slot] = std::make_unique<HudElement>(m.dpsId, m.player);
}

HudDrc::~HudDrc() = default;

// The HUD's GamePad part's minimap: its icons and the floors' indicator on HUD_MENU_COMMANDER (FIRe's
// player 7) (docs/gameplay/minimap.md 4).
namespace {

constexpr u32 kPlayer = 7;

void event(const char* name, std::initializer_list<std::string> values) {
    if (!g_FIRe_FIRe_Interface) return;
    std::vector<const char*> args;
    for (const std::string& v : values) args.push_back(v.c_str());
    g_FIRe_FIRe_Interface->eventCall(kPlayer, name, u16(args.size()), args.data());
}

std::string d(i32 v) { return std::to_string(v); }  // "%d" (DAT_10319260)

std::unique_ptr<HudElement> added(const char* event_, const std::string& name) {
    event(event_, {name});
    return std::make_unique<HudElement>(name, kPlayer);  // 0x101252B0
}

}  // namespace

std::unique_ptr<HudElement> HudDrc::itemAdd(u32 index) {
    // 0x10129E40
    return added("AddMiniMapItemEvent", "miniMap_" + std::to_string(index));
}

std::unique_ptr<HudElement> HudDrc::objectiveAdd(u32 index, bool arrow) {
    // 0x10129EB0
    return added("AddMiniMapObjectiveEvent", (arrow ? "miniMapObjArrow_" : "miniMapObj_") + std::to_string(index));
}

std::unique_ptr<HudElement> HudDrc::dangerAdd(u32 index) {
    // 0x10129DD0
    return added("AddMiniMapObjectiveEvent", "miniMapDanger_" + std::to_string(index));
}

void HudDrc::itemRemove(u32 index) {
    // 0x1012AE60
    event("RemoveMiniMapItemEvent", {"miniMap_" + std::to_string(index)});
}

void HudDrc::objectiveRemove(u32 index, bool arrow) {
    // 0x1012AEB0
    event("RemoveMiniMapObjectiveEvent", {(arrow ? "miniMapObjArrow_" : "miniMapObj_") + std::to_string(index)});
}

void HudDrc::dangerRemove(u32 index) {
    // 0x1012AE10
    event("RemoveMiniMapObjectiveEvent", {"miniMapDanger_" + std::to_string(index)});
}

void HudDrc::popupDisplay(bool shown, const std::string& a, i32 b, const std::string& c, i32 dd, const std::string& e,
                          i32 f, const std::string& g, i32 h, const std::string& i, i32 j) {
    // 0x1012A140: the numbers as "%d" in their order with the texts between
    event("DisplayPopUpMinimapEvent", {d(shown ? 1 : 0), a, d(b), c, d(dd), e, d(f), g, d(h), i, d(j)});
}

void HudDrc::floorsSet(i32 count, i32 rank, i32 rank2, const std::vector<i32>& ids) {
    // 0x1012A240: the count, the ranks + 1, the list's first six
    auto id = [&](size_t k) { return d(k < ids.size() ? ids[k] : 0); };
    event("setZMinimapEvent", {d(count), d(rank + 1), d(rank2 + 1), id(0), id(1), id(2), id(3), id(4), id(5)});
}

void HudDrc::floorObjectiveSet(i32 rank, i32 mark) {
    // 0x1012A3A0
    event("setZMinimapObjectiveEvent", {d(rank + 1), d(mark)});
}

void HudDrc::floorsReset() {
    // 0x1012A920
    event("setZMinimapEvent", {d(7), d(1), d(7), d(1), d(1), d(1), d(1), d(1), d(1)});
    for (i32 floor = 1; floor <= 6; floor++) event("setZMinimapObjectiveEvent", {d(floor), d(0)});
}

void HudDrc::start() {
    // 0x1012C310: (0x10128490, 0x10127FB0: [I] not mirrored) the elements made in its order, +0x28 shown
    for (size_t slot : {0, 2, 1, 3, 4, 5, 6, 7, 16, 8}) elements_[slot]->elementCreate();  // vt+0x14
    elements_[8]->visibleSet(true);  // (the inline 0x10098A80(1))
    for (size_t slot : {9, 10, 12, 11, 13, 14, 15, 17, 18}) elements_[slot]->elementCreate();
}

void HudDrc::update(f32 dt) {
    // 0x10130975
    for (size_t slot : {0, 6, 7, 16, 2, 1, 3, 4, 5}) elements_[slot]->update(dt);  // vt+0x10
}

// The HUD's GamePad part's scanner: the TV HUD's scanner and its info lines (docs/gameplay/scanner.md 6).
void HudDrc::scannerDisplay(bool shown, i32 progress, const std::string& name, const std::string& line1,
                            const std::string& line2, i32 icon, i32 level, i32 last) {
    // 0x1012A650: sent when one of them changed (0x10129270 against +0xB8..+0xD4): HUD.fir's
    // displayScannerEvent(shown, progress, name, last, line1, line2, icon, level) on player 4, the numbers
    // as "%d"
    const ScannerShown now{shown, progress, name, line1, line2, icon, level, last};
    if (scannerSent_ && now == scanner_) return;
    scanner_ = now;
    scannerSent_ = true;
    if (!g_FIRe_FIRe_Interface) return;
    const std::string a0 = std::to_string(shown ? 1 : 0), a1 = std::to_string(progress), a3 = std::to_string(last),
                      a6 = std::to_string(icon), a7 = std::to_string(level);
    const char* args[8] = {a0.c_str(),    a1.c_str(),    name.c_str(), a3.c_str(),
                           line1.c_str(), line2.c_str(), a6.c_str(),   a7.c_str()};

    g_FIRe_FIRe_Interface->eventCall(4, "displayScannerEvent", 8, args);
}

void HudDrc::scannerLineDisplay(bool shown, i32 index, const std::string& text, i32 icon, bool flag) {
    // 0x1012A790: sent when one of them changed (0x10129300 against +0xD8..+0xE8): displayLootEvent(shown,
    // index + 1, text, icon, flag) on player 4, the numbers as "%d"
    const ScannerLine now{shown, index, text, icon, flag};
    if (lineSent_ && now == line_) return;
    line_ = now;
    lineSent_ = true;
    if (!g_FIRe_FIRe_Interface) return;
    const std::string a0 = std::to_string(shown ? 1 : 0), a1 = std::to_string(index + 1), a3 = std::to_string(icon),
                      a4 = std::to_string(flag ? 1 : 0);
    const char* args[5] = {a0.c_str(), a1.c_str(), text.c_str(), a3.c_str(), a4.c_str()};

    g_FIRe_FIRe_Interface->eventCall(4, "displayLootEvent", 5, args);
}

void HudDrc::scannerInit(const std::string& a, const std::string& b, const std::string& c, const std::string& d) {
    // 0x1012B170: scannerInitEvent(a, b, c, d) on player 4
    if (!g_FIRe_FIRe_Interface) return;
    const char* args[4] = {a.c_str(), b.c_str(), c.c_str(), d.c_str()};
    g_FIRe_FIRe_Interface->eventCall(4, "scannerInitEvent", 4, args);
}

void HudDrc::scannerLight(i32 visible, i32 state) {
    // 0x1012B1B0: setScannerLightEvent(visible, state, text) on player 4; the text is the empty wide string
    // (0x103191A0) whatever 0x101D83E0 loaded for its page
    if (!g_FIRe_FIRe_Interface) return;
    const std::string a0 = std::to_string(visible), a1 = std::to_string(state);
    const char* args[3] = {a0.c_str(), a1.c_str(), ""};
    g_FIRe_FIRe_Interface->eventCall(4, "setScannerLightEvent", 3, args);
}

}  // namespace Rabbids
