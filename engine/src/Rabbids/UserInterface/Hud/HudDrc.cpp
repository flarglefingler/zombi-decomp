#include "Rabbids/UserInterface/Hud/HudDrc.h"

#include <string>

#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"

// HudDrc (source): the HUD's GamePad part. Its constructor makes the commander's HUD elements on the GamePad's movies;
// start and update run them; the minimap's senders (itemAdd ... floorsReset) add and remove its icons and set the
// floors' indicator on HUD_MENU_COMMANDER; the scanner's senders (scannerDisplay ... scannerLight) send the scanner's
// HUD events to the TV HUD, only when a value changed.
// Was: hud_drc.cpp, hud_drc_minimap.cpp, hud_drc_scanner.cpp.
// Specified in docs/gameplay/inventory.md 9.1 (the part), docs/gameplay/minimap.md 4 and docs/gameplay/scanner.md 6.

namespace Rabbids {

namespace {
// FIRe's players this part's elements and events go to (docs/formats/fire.md 2: the movie each one runs)
constexpr u32 kFirePlayerAsymmetricHud = 0;   // HUD_ASYMETRIC (the header's "TV" player 0)
constexpr u32 kFirePlayerCommander = 2;       // HUD_COMMANDER
constexpr u32 kFirePlayerTvHud = 4;           // HUD: the scanner's events go to the TV HUD
constexpr u32 kFirePlayerMenuCommander = 7;   // HUD_MENU_COMMANDER: the minimap's
}  // namespace

HudDrc::HudDrc(u32 firePlayer) : firePlayer_(firePlayer) {
    // 0x10128A30: the elements (0x101252B0 with the dps id and FIRe's player), in the constructor's
    // order of making: +0x20, +0x24, +0x48, +0x08, +0x0C, +0x10, +0x14, +0x18, +0x1C, +0x28, +0x2C,
    // +0x30, +0x38, +0x34, +0x3C, +0x40, +0x44, +0x4C, +0x50
    struct Made {
        size_t slot;  // (offset − 8) / 4
        const char* dpsId;
        u32 player;
    };

    const Made made[] = {{kButtonSonar, "dps_button_sonar", kFirePlayerMenuCommander},
                         {kButtonSonarGauge, "dps_button_sonar_jauge", kFirePlayerMenuCommander},
                         {kMinimapPopup, "dps_minimap_popup", kFirePlayerMenuCommander},
                         {kSonarWave, "dps_sonarWave", kFirePlayerMenuCommander},
                         {kPlayerArrow, "dps_playerArrow", kFirePlayerMenuCommander},
                         {kPlayerIcon, "dps_player", kFirePlayerMenuCommander},
                         {kHealthBar, "dps_healthBar", kFirePlayerCommander},
                         {kMissionRecap, "dps_missionRecap", kFirePlayerCommander},
                         {kTotoLockpick, "dps_totoLockpick", kFirePlayerCommander},
                         {kLogInfoContainer, "dps_logInfoMessage_container", kFirePlayerAsymmetricHud},
                         {kPowerUpActivate, "dps_PowerUp_Activate", kFirePlayerAsymmetricHud},
                         {kSelectionScreen, "dps_SelectionScreen", kFirePlayerAsymmetricHud},
                         {kLevelUpButton, "dps_LevelUpButton", kFirePlayerAsymmetricHud},
                         {kConfirmButton, "dps_ConfirmButton", kFirePlayerAsymmetricHud},
                         {kXpBar, "dps_XPBar", kFirePlayerAsymmetricHud},
                         {kLevelNumberZombie, "dps_levelNr_zombie", kFirePlayerAsymmetricHud},
                         {kTextLevel, "dps_text_level", kFirePlayerAsymmetricHud},
                         {kSpeedUp, "dps_drc_speedUp", kFirePlayerAsymmetricHud},
                         {kOrdering, "dps_ordering", kFirePlayerAsymmetricHud}};

    for (const Made& element : made)
        elements_[element.slot] = std::make_unique<HudElement>(element.dpsId, element.player);
}

HudDrc::~HudDrc() = default;

// The HUD's GamePad part's minimap: its icons and the floors' indicator on HUD_MENU_COMMANDER (FIRe's
// player 7) (docs/gameplay/minimap.md 4).
namespace {

// The floors' indicator (setZMinimapEvent): the floors it can show and the blank values floorsReset sends
constexpr i32 kFloorCount = 6;
constexpr i32 kFloorsBlankCount = 7;      // the count of floors a reset gives
constexpr i32 kFloorsBlankRank = 1;       // [I] the player's floor (rank + 1) of a reset
constexpr i32 kFloorsBlankRankTwo = 7;    // [I] the second rank (+ 1) of a reset
constexpr i32 kFloorsBlankId = 1;         // each of the six floor ids of a reset

void event(const char* name, std::initializer_list<std::string> values) {
    if (!g_FIRe_FIRe_Interface) return;
    std::vector<const char*> args;
    for (const std::string& value : values) args.push_back(value.c_str());
    g_FIRe_FIRe_Interface->eventCall(kFirePlayerMenuCommander, name, u16(args.size()), args.data());
}

std::string decimal(i32 value) { return std::to_string(value); }  // "%d" (DAT_10319260)

std::unique_ptr<HudElement> added(const char* eventName, const std::string& name) {
    event(eventName, {name});
    return std::make_unique<HudElement>(name, kFirePlayerMenuCommander);  // 0x101252B0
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

void HudDrc::popupDisplay(bool shown, const std::string& text1, i32 value1, const std::string& text2, i32 value2,
                          const std::string& text3, i32 value3, const std::string& text4, i32 value4,
                          const std::string& text5, i32 value5) {
    // 0x1012A140: the numbers as "%d" in their order with the texts between
    event("DisplayPopUpMinimapEvent", {decimal(shown ? 1 : 0), text1, decimal(value1), text2, decimal(value2), text3,
                                       decimal(value3), text4, decimal(value4), text5, decimal(value5)});
}

void HudDrc::floorsSet(i32 count, i32 rank, i32 rank2, const std::vector<i32>& ids) {
    // 0x1012A240: the count, the ranks + 1, the list's first six
    auto id = [&](size_t k) { return decimal(k < ids.size() ? ids[k] : 0); };
    event("setZMinimapEvent",
          {decimal(count), decimal(rank + 1), decimal(rank2 + 1), id(0), id(1), id(2), id(3), id(4), id(5)});
}

void HudDrc::floorObjectiveSet(i32 rank, i32 mark) {
    // 0x1012A3A0
    event("setZMinimapObjectiveEvent", {decimal(rank + 1), decimal(mark)});
}

void HudDrc::floorsReset() {
    // 0x1012A920
    event("setZMinimapEvent", {decimal(kFloorsBlankCount), decimal(kFloorsBlankRank), decimal(kFloorsBlankRankTwo),
                               decimal(kFloorsBlankId), decimal(kFloorsBlankId), decimal(kFloorsBlankId),
                               decimal(kFloorsBlankId), decimal(kFloorsBlankId), decimal(kFloorsBlankId)});
    for (i32 floor = 1; floor <= kFloorCount; floor++) event("setZMinimapObjectiveEvent", {decimal(floor), decimal(0)});
}

void HudDrc::start() {
    // 0x1012C310: (0x10128490, 0x10127FB0: [I] not mirrored) the elements made in its order, +0x28 shown
    for (size_t slot : {kSonarWave, kPlayerIcon, kPlayerArrow, kHealthBar, kMissionRecap, kTotoLockpick, kButtonSonar,
                        kButtonSonarGauge, kMinimapPopup, kLogInfoContainer})
        elements_[slot]->elementCreate();  // vt+0x14
    elements_[kLogInfoContainer]->visibleSet(true);  // (the inline 0x10098A80(1))
    for (size_t slot : {kPowerUpActivate, kSelectionScreen, kLevelUpButton, kConfirmButton, kXpBar, kLevelNumberZombie,
                        kTextLevel, kSpeedUp, kOrdering})
        elements_[slot]->elementCreate();
}

void HudDrc::update(f32 dt) {
    // 0x10130975
    for (size_t slot : {kSonarWave, kButtonSonar, kButtonSonarGauge, kMinimapPopup, kPlayerIcon, kPlayerArrow,
                        kHealthBar, kMissionRecap, kTotoLockpick})
        elements_[slot]->update(dt);  // vt+0x10
}

// The HUD's GamePad part's scanner: the TV HUD's scanner and its info lines (docs/gameplay/scanner.md 6).
namespace {
// The number of arguments of each scanner event
constexpr u16 kDisplayScannerArguments = 8;
constexpr u16 kDisplayLootArguments = 5;
constexpr u16 kScannerInitArguments = 4;
constexpr u16 kScannerLightArguments = 3;
}  // namespace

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
    const std::string shownText = std::to_string(shown ? 1 : 0), progressText = std::to_string(progress),
                      lastText = std::to_string(last), iconText = std::to_string(icon),
                      levelText = std::to_string(level);
    const char* args[kDisplayScannerArguments] = {shownText.c_str(), progressText.c_str(), name.c_str(),
                                                  lastText.c_str(),  line1.c_str(),        line2.c_str(),
                                                  iconText.c_str(),  levelText.c_str()};

    g_FIRe_FIRe_Interface->eventCall(kFirePlayerTvHud, "displayScannerEvent", kDisplayScannerArguments, args);
}

void HudDrc::scannerLineDisplay(bool shown, i32 index, const std::string& text, i32 icon, bool flag) {
    // 0x1012A790: sent when one of them changed (0x10129300 against +0xD8..+0xE8): displayLootEvent(shown,
    // index + 1, text, icon, flag) on player 4, the numbers as "%d"
    const ScannerLine now{shown, index, text, icon, flag};
    if (lineSent_ && now == line_) return;
    line_ = now;
    lineSent_ = true;
    if (!g_FIRe_FIRe_Interface) return;
    const std::string shownText = std::to_string(shown ? 1 : 0), indexText = std::to_string(index + 1),
                      iconText = std::to_string(icon), flagText = std::to_string(flag ? 1 : 0);
    const char* args[kDisplayLootArguments] = {shownText.c_str(), indexText.c_str(), text.c_str(), iconText.c_str(),
                                               flagText.c_str()};

    g_FIRe_FIRe_Interface->eventCall(kFirePlayerTvHud, "displayLootEvent", kDisplayLootArguments, args);
}

void HudDrc::scannerInit(const std::string& text1, const std::string& text2, const std::string& text3,
                         const std::string& text4) {
    // 0x1012B170: scannerInitEvent(a, b, c, d) on player 4
    if (!g_FIRe_FIRe_Interface) return;
    const char* args[kScannerInitArguments] = {text1.c_str(), text2.c_str(), text3.c_str(), text4.c_str()};
    g_FIRe_FIRe_Interface->eventCall(kFirePlayerTvHud, "scannerInitEvent", kScannerInitArguments, args);
}

void HudDrc::scannerLight(i32 visible, i32 state) {
    // 0x1012B1B0: setScannerLightEvent(visible, state, text) on player 4; the text is the empty wide string
    // (0x103191A0) whatever 0x101D83E0 loaded for its page
    if (!g_FIRe_FIRe_Interface) return;
    const std::string visibleText = std::to_string(visible), stateText = std::to_string(state);
    const char* args[kScannerLightArguments] = {visibleText.c_str(), stateText.c_str(), ""};
    g_FIRe_FIRe_Interface->eventCall(kFirePlayerTvHud, "setScannerLightEvent", kScannerLightArguments, args);
}

}  // namespace Rabbids
