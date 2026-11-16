// The game manager's HUD reset (Hud's 0x1012DAD0): every variable of the HUD's movie sent back to
// its blank value, as the game flow's front-end return does (0x1019F7F0, docs/gameplay/flow/death.md).

#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/hud_subtitle.h"
#include "Rabbids/UserInterface/Hud/string_format.h"
#include "Rabbids/Library/Interfaces.h"
#include "Rabbids/UserInterface/Hud/TutorialManager.h"

namespace Rabbids {

namespace {
constexpr u32 kDrcFirePlayer = 8;  // watchYourDRCEvent's player (0x1012DB2B: the call's first argument)

// The game flow's +0xFC, 7 from its constructor (0x1019B040): the human and zombie point events send it
// (0x1012CC90, 0x1012CE00). [I] Nothing else is known to write it in the campaign: not mirrored as a
// member, taken at its constructor's value (docs/deviations.md T330)
constexpr i32 kFlowPointsValue = 7;

void event(u32 player, const char* name, std::initializer_list<std::string> args) {
    if (!g_FIRe_FIRe_Interface) return;
    const char* argv[10] = {};
    u16 n = 0;
    for (const std::string& a : args) argv[n++] = a.c_str();
    g_FIRe_FIRe_Interface->eventCall(player, name, n, argv);
}

std::string number(i32 v) { return formatW(8, 7, "%d", v); }  // L"%d" 0x10319260
}  // namespace

void Hud::pointEvent(const char* name, i32 points, i32 level) {
    // 0x1012CC90 (displayHumanPointEvent) and 0x1012CE00 (displayZombiePointEvent): the points, the level
    // clamped to 0..5, the game flow's +0xFC and the two team names of the scoreboard manager
    // (DAT_1039713C, 0x64B377B9: +0x34 and +0x5C, the pair chosen by its +0x80 and +0x58). [I] The
    // campaign never gives it names (the multiplayer's), so both are empty
    level = level < 0 ? 0 : level > 5 ? 5 : level;
    const std::string a = number(points), b = formatW(0x20, 0x1F, "%d", level);
    const std::string c = formatW(0x20, 0x1F, "%d", kFlowPointsValue);
    event(firePlayer_, name, {a, b, c, std::string(), std::string()});

    // With +0xDD and +0xDC both set the same event goes to FIRe's player 0 too
    if (drcHud_ && drcMode_) event(0, name, {a, b, c, std::string(), std::string()});
}

void Hud::reset() {
    // 0x1012DAD0: the FIRe player's display back to the game player's; the active text emptied (icon −1)
    // and sent (0x1012E530(0, "", −1), 0x1012EEE0(0, 0)); the GamePad's HUD flags (+0xDC, +0xDD) cleared;
    // the subtitle emptied (0x1012ED30(0, "", 0)); the tutorial window sent again (0x102F1980(1)); then
    // the movie's variables blanked, in this order
    if (g_FIRe_FIRe_Interface) g_FIRe_FIRe_Interface->playerDisplaySet(firePlayer_, i16(player_));  // vt+0x4C
    activeTextSet(false, std::string(), -1);
    activeTextSend(0, false);
    drcMode_ = false;
    drcHud_ = false;
    hudSubtitle(false, "", 0.0f);
    if (TutorialManager* t = TutorialManager::instance()) t->windowRefresh(true);
    event(kDrcFirePlayer, "watchYourDRCEvent", {number(0), std::string()});
    event(firePlayer_, "updatePlayerStatusEvent", {number(0), number(0), number(0)});
    cctvLogShow(false, std::string());
    recapDisplay(0, 1);
    weaponDisplay(0);
    event(firePlayer_, "displaySkillEvent", {number(0), std::string()});

    // 0x10130A70(0, 0, 0, 0): updateComboEvent (the third and fourth "+%d" of 0x1032E1E4 when not blank)
    event(firePlayer_, "updateComboEvent",
          {number(0), formatW(0x20, 0x1F, "+%d", 0), std::string(), std::string(), std::string()});
    event(firePlayer_, "updateChronoTextEvent", {number(0), std::string()});
    event(firePlayer_, "displayInfoScoreEvent", {number(0), std::string()});
    pointEvent("displayHumanPointEvent", 0, 0);
    pointEvent("displayZombiePointEvent", 0, 0);
    dpadInventoryDisplay(0, 0, 0, 0, 0, 5, 5, 5, 5);
    event(firePlayer_, "displayDeadScreenMultiEvent", {number(0), std::string(), std::string(), std::string()});

    // 0x10130B60(0, "", 1): updateScoreDeathmatchEvent (the scoreboard manager's name last)
    event(firePlayer_, "updateScoreDeathmatchEvent", {number(0), std::string(), number(1), std::string()});

    // updatePowerTimerEvent twice: (0, "1", 1, "1") and (0, "2", 1, "1") (L"1" 0x10318CF8, L"2" 0x10318CFC)
    event(firePlayer_, "updatePowerTimerEvent", {number(0), "1", number(1), "1"});
    event(firePlayer_, "updatePowerTimerEvent", {number(0), "2", number(1), "1"});
    recapHideAll(1);
    lootLogClear();  // 0x1012E070
    infoLogClear();  // 0x1012DF50

    // (+0x08 set: 0x1012D0A0(0), which does nothing with +0xDD clear)
    partsDelete();   // 0x1012E190
}

}  // namespace Rabbids
