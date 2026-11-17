#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/FireManager.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/UserInterface/Hud/HudDrc.h"
#include "Rabbids/UserInterface/Hud/HudLogs.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/Hud/TutorialManager.h"

// Hud (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   hud.cpp                        (no class of its own)
//   hud_reset.cpp                  (no class of its own)
//   hud_recap.cpp                  (no class of its own)
//   hud_cctv_log.cpp               (no class of its own)

namespace Rabbids {

namespace {
// [I] The game flags (DAT_10379E8C +0x10CC -> +0x84) the HUD reads are taken as clear, there's no
// game flow: bit 6 (the asymmetric multiplayer) and 12 (its keyboard player, the Wii Remote's
// crosshairs)
constexpr bool kFlag6 = false, kFlag12 = false;

// A wide "%d" (0x102FDC20 with L"%d")
std::string number(i32 v) { return std::to_string(v); }

void event(u32 player, const char* name, std::initializer_list<std::string> args) {
    if (!g_FIRe_FIRe_Interface) return;
    const char* argv[10] = {};
    u16 n = 0;
    for (const std::string& a : args) argv[n++] = a.c_str();
    g_FIRe_FIRe_Interface->eventCall(player, name, n, argv);
}
}  // namespace

Hud::Hud(u32 player, u32 firePlayer) : player_(player), firePlayer_(firePlayer) {}

Hud::~Hud() { partsDelete(); }

void Hud::partsDelete() {
    // 0x1012E190: the hit screen, the HUD elements, the crosshairs and the GamePad's part (its
    // 0x10128F90)
    hitScreen_.reset();
    for (auto& e : elements_) e.reset();
    for (auto& c : crosshairs_) c.reset();
    drcPart_.reset();

    // The survivors' tags: each one removed with its event (the entries stay while they are walked),
    // then the references let go and the list emptied
    for (size_t i = 0; i < tags_.size(); i++) gamerTagRemove(tags_[i].id, true);
    tags_.clear();
}

void Hud::infoLogClear() {
    // 0x1012DF50: the same for the info messages
    event(firePlayer_, "DisplayLogInfoMessageEvent", {number(0)});
    infoTimer_ = -1;
}

void Hud::init() {
    // 0x1012F690
    reset_ = false;
    lootLogClear();
    infoLogClear();
    partsDelete();
    crosshairs_[0] = std::make_unique<Viseur>(kFlag12 ? "viseur_wiiMote_1" : "viseur0", firePlayer_);
    crosshairs_[1] = std::make_unique<Viseur>(kFlag12 ? "viseur_wiiMote_2" : "viseur1", firePlayer_);
    crosshairs_[2] = std::make_unique<Viseur>("viseur2", firePlayer_);
    crosshairs_[3] = std::make_unique<ViseurDouble>("viseur3", "viseur3Sub", firePlayer_);
    crosshairs_[4] = std::make_unique<Crosshair>(firePlayer_);
    crosshairs_[5] = std::make_unique<Viseur>("viseur2", firePlayer_);

    // +0xD8, the GamePad's part (0x10128A30 with FIRe's player), only with +0xDD
    if (drcHud_) drcPart_ = std::make_unique<HudDrc>(firePlayer_);
    hitScreen_ = std::make_unique<HudHitScreen>("hitScreen", 2, firePlayer_);
    const char* const kElements[10] = {"dps_healthBar",
                                       "dps_rebirth_message",
                                       "dps_logloot_container",
                                       "dps_logInfoMessage_container",
                                       "dps_gamertag_message",
                                       "dps_XP_Bar",
                                       "dps_levelNr_player",
                                       "dps_speedUpIcon",
                                       "dps_battery_power_indicator",
                                       "dps_ammo_indicator"};

    for (size_t i = 0; i < 10; i++) elements_[i] = std::make_unique<HudElement>(kElements[i], firePlayer_);
    initDone_ = true;
}

void Hud::start() {
    // 0x1012CF70
    if (!reset_ && drcHud_ && g_FIRe_FIRe_Interface) {
        // The GamePad's movies on its display (vt+0x4C)
        if (drcMode_) {
            g_FIRe_FIRe_Interface->playerDisplaySet(0, 2);
        } else {
            g_FIRe_FIRe_Interface->playerDisplaySet(2, 2);
            g_FIRe_FIRe_Interface->playerDisplaySet(1, 2);
            g_FIRe_FIRe_Interface->playerDisplaySet(5, 2);
        }
    }

    if (!initDone_) return;  // [I] (the DLL has no check: init always ran before)
    hitScreen_->elementCreate();
    for (auto& e : elements_) e->elementCreate();

    // The two logs' containers shown unless they are already (vt+0x90)
    for (size_t i : {size_t(2), size_t(3)}) {
        HudElement& e = *elements_[i];
        const bool visible =
            g_FIRe_FIRe_Interface && g_FIRe_FIRe_Interface->isMovieElementVisible(e.player(), e.element());

        if (!visible || (e.flags() & 2) || !(e.flags() & 1)) e.flagsSet(e.flags() | 3);
    }

    for (auto& c : crosshairs_) c->elementCreate();

    // The GamePad's part's start (+0xD8, 0x1012C310)
    if (drcPart_) drcPart_->start();
}

void Hud::update(f32 dt) {
    // 0x10130020
    if (!initDone_) return;  // [I] (as above)

    // 0x10130C20: the queue's timer (+0xE0) and the queued item's show when it runs out (the queue,
    // +0xE4 / +0xE8, stays empty here)
    if (0.0f < queueTimer_) {
        queueTimer_ -= dt;
        if (queueTimer_ <= 0.0f) queueTimer_ = 0;
    }

    for (u32 i = 0; i < 6; i++) {
        if (i != crosshair_) crosshairs_[i]->visibleSet(false);  // vt+0x14(0)
        crosshairs_[i]->update(dt);                              // vt+0x20
    }

    // The loot log's lines (+0xA0: vt+0x10 each); (the info log's, +0xB0: none here)
    for (LootLine& l : lootLines_) l.element->update(dt);
    hitScreen_->update();  // 0x1012C6D0
    for (auto& e : elements_) e->update(dt);  // vt+0x10

    // The rebirth message (+0x1C, Exec_DisplayRebirthMessage's): 1 sends it every frame
    // (0x1012FD00(1)) and counts its time (+0x24, 0 on its first frame) until past its duration
    // (+0x28), then 0; 0 sends its frame 45 (dps_rebirth_message's OFF) and goes back to −1, where
    // nothing happens
    if (rebirthState_ == 1) {
        rebirthLogSend();
        rebirthTime_ = rebirthTime_ == -1.0f ? 0.0f : rebirthTime_ + dt;
        if (rebirthDuration_ <= rebirthTime_ && rebirthTime_ != rebirthDuration_) rebirthState_ = 0;
    } else if (rebirthState_ == 0) {
        HudElement& m = *elements_[kRebirthMessage];
        if (m.frame() != 0x2D || !(m.flags() & 4)) {
            m.flagsSet(m.flags() | 0xC);
            m.frameSet(0x2D);
        }

        rebirthShown_ = false;
        rebirthState_ = -1;
        rebirthTime_ = -1;
    }

    if (dirty_) activeTextSend(activeTextEmpty() ? 0 : 1, true);
    FireManager* fm = FireManager::instance();
    if (fm && fm->commandGet("ClearCross") != 0 && activeTextEmpty()) {
        slots_ = {};
        activeTextSend(0, true);
    }

    // The loot log's slide and fade (+0xC4 >= 0); (the info log's, +0xC8: not here)
    lootUpdate(dt);

    // The GamePad's part's elements (+0xD8, the campaign's: 0x10130975)
    if (drcPart_) drcPart_->update(dt);
}

void Hud::rebirthLogSend() {
    // 0x1012FD00(1)
    PlayerManager* pm = PlayerManager::instance();
    const Player* player = pm ? pm->player(0) : nullptr;  // 0x102DBCF0(0), slot +0x10C8
    if (!player || player->state != 0 || !player->actor) return;  // 0x102DB610(.., 4)

    // The slot's DNA copy (+0x3D0, 0x101BE800's from the save's player state)
    const reflx::View dna = player->dna();
    const i32 s = i32(player->playTime);  // cvttsd2si of +0x448
    const std::string time = formatW(0x10, 0xF, "%02d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
    StringStruct text;

    text.owner = pm->localizationMenuBank();  // +0x1000
    text.txtRank = 7;
    text.subRank = 0;
    auto label = [&](i32 id) {
        text.txdRank = id;
        return text.text();  // 0x10010D10 (L"" without a text)
    };

    event(firePlayer_, "SetRebirthLogEvent",
          {pm->survivorName(dna), label(0x26), PlayerManager::survivorAge(dna), label(0x27), pm->survivorJob(dna),
           label(0x28), time});
    if (!rebirthShown_) {
        HudElement& m = *elements_[kRebirthMessage];
        m.visibleSet(true);  // 0x10098A80(1)
        if (m.frame() != 2 || !(m.flags() & 4)) {
            m.flagsSet(m.flags() | 0xC);
            m.frameSet(2);
        }

        rebirthShown_ = true;
    }
}

void Hud::weaponDisplay(u8 shown) {
    // 0x1012EFE0
    event(firePlayer_, "displayWeaponEvent", {formatW(8, 7, "%d", i32(shown))});
}

void Hud::mountedWeaponDisplay(i32 ammunition, i32 magazineSize, bool overheated) {
    // 0x10130DB0's mounted-gun branch. 0x10130FD0 maps weapon 10 to icon 21;
    // the count goes in the fifth argument, coloured by empty/full/part-filled.
    const char* color = ammunition == 0 ? "#CC0000" : ammunition == magazineSize ? "#99FF00" : "#FFFFFF";
    const std::string count = formatW(32, 31, "<font color=\"%s\">%.2d</font>", color, ammunition);
    event(firePlayer_, "updateWeaponEvent", {"21", "", "0", overheated ? "1" : "0", count, "00"});
}

void Hud::fadeDisplay(i32 on) {
    // 0x1012EC70 (the whole argument, unlike 0x1012EFE0's byte)
    event(firePlayer_, "displayFadeEvent", {formatW(8, 7, "%d", on)});
}

void Hud::dpadInventoryDisplay(i32 a, i32 b, i32 c, i32 d, i32 e, i32 f, i32 g, i32 h, i32 i) {
    // 0x1012EB30
    event(firePlayer_, "displayDpadInventoryEvent",
          {formatW(8, 7, "%d", a), formatW(8, 7, "%d", f), formatW(8, 7, "%d", g), formatW(8, 7, "%d", h),
           formatW(8, 7, "%d", i), formatW(0x20, 0x1F, "%.2d", b), formatW(0x20, 0x1F, "%.2d", c),
           formatW(0x20, 0x1F, "%.2d", d), formatW(0x20, 0x1F, "%.2d", e)});
}

void Hud::hitScreenAlphaSet(f32 a) {
    // 0x1012FCB0
    if (hitScreen_) hitScreen_->alphaSet(a);
}

void Hud::hitScreenVisibleSet(bool v) {
    // 0x1012FCD0
    if (hitScreen_) hitScreen_->visibleSet(v);
}

bool Hud::isDrc() const {
    PlayerManager* pm = PlayerManager::instance();
    const Player* p = pm ? pm->slot(firePlayer_ == 4 ? 0 : 1) : nullptr;
    return p ? p->type == 4 : true;
}

void Hud::activeTextSet(bool show, const std::string& text, i32 icon) {
    // 0x1012E530
    const i32 original = icon;
    if (kFlag6 && kFlag12) icon = -1;
    auto slot = [&](std::string& s) {
        const std::string& want = show ? text : std::string();
        if (s != want) {
            dirty_ = true;
            s = want;
        }
    };

    switch (icon) {
        case 5:
            slot(slots_[0]);
            return;  // +0x74
        case 4:
            slot(slots_[1]);
            return;  // +0x78
        case 1:
            slot(slots_[2]);
            return;  // +0x7C
        case 2:
            slot(slots_[3]);
            return;  // +0x80
        default:
            break;
    }

    if (!activeTextEmpty()) dirty_ = true;
    if (kFlag6 && kFlag12) icon = original;
    slots_ = {};

    // [I] The extra text, text list 7's line 0x19 for icon 0x1C (the player manager's +0x1000
    // texts, 0x10010D10), isn't fetched: no prompt here has that icon
    event(firePlayer_, "displayActiveText2Event",
          {number(show ? 1 : 0), text, number(icon < 1 ? 10 : icon), number(isDrc() ? 1 : 0), std::string()});
}

void Hud::activeTextSend(i32 visible, bool keep) {
    // 0x1012EEE0
    if (!keep) visible = 2;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->playerMovieLoaded(firePlayer_) || !fire->movieRunGet(firePlayer_)) return;
    event(firePlayer_, "displayActiveTextEvent",
          {number(visible), number(isDrc() ? 1 : 0), slots_[0], slots_[1], slots_[2], slots_[3]});
    dirty_ = false;
}

bool Hud::activeTextEmpty() const {
    for (const std::string& s : slots_)
        if (!s.empty()) return false;
    return true;
}

i32 Hud::icon(i32 type, i32 action, i32 press) {
    // 0x1012F200 (its lookups on the player manager, ECX)
    const PlayerManager* pm = PlayerManager::instance();
    if (!pm) return 0;
    const i32 g = pm->padGroup(type, action);

    if (type == 4) {
        switch (g) {
            case 0:
                return 5;
            case 1:
                return 4;
            case 2:
                return 1;
            case 3:
                return 2;
            case 0xB:
                return 0xC;
            case 0xC:
                return 0xD;
            case 0xD:
                return press == 1 ? 0x1B : 6;
            case 0xE:
            case 0x18:
                return press == 1 ? 0x1C : 3;
            case 0x15:
                return 9;
            default:
                return 0;
        }
    }

    if (type == 1) {
        switch (g) {
            case 0:
                return 5;
            case 1:
                return 4;
            case 2:
                return 1;
            case 3:
                return 2;
            case 0xD:
                return 0xC;
            case 0xE:
                return 0xD;
            case 0xF:
                return press == 1 ? 0x1B : 6;
            case 0x10:
                return press == 1 ? 0x1C : 3;
            case 0x16:
                return press == 1 ? 7 : 3;
            default:
                return 0;
        }
    }

    if (type == 2 || type == 3) {
        switch (g) {
            case 0:
                return 5;
            case 1:
                return 4;
            case 2:
                return 1;
            case 3:
                return 2;
            case 0xB:
                return press == 1 ? 0x1B : 6;
            case 0xC:
            case 0x16:
                return press == 1 ? 0x1C : 3;
            case 0xD:
                return 0xC;
            case 0xE:
                return 0xD;
            default:
                return 0;
        }
    }

    if (type == 5) {
        switch (g) {
            case 0:
                return 5;
            case 1:
            case 0x15:
                return 0x18;
            case 2:
                return 0x16;
            case 3:
                return 0x17;
            case 4:
                return 0x1A;
            case 5:
                return 0x19;
            default:
                return 0;
        }
    }

    return 0;
}

// The game manager's HUD reset (Hud's 0x1012DAD0): every variable of the HUD's movie sent back to
// its blank value, as the game flow's front-end return does (0x1019F7F0, docs/gameplay/flow/death.md).
namespace {
constexpr u32 kDrcFirePlayer = 8;  // watchYourDRCEvent's player (0x1012DB2B: the call's first argument)

// The game flow's +0xFC, 7 from its constructor (0x1019B040): the human and zombie point events send it
// (0x1012CC90, 0x1012CE00). [I] Nothing else is known to write it in the campaign: not mirrored as a
// member, taken at its constructor's value (docs/deviations.md T330)
constexpr i32 kFlowPointsValue = 7;

std::string numberWide(i32 v) { return formatW(8, 7, "%d", v); }  // L"%d" 0x10319260
}  // namespace

void Hud::pointEvent(const char* name, i32 points, i32 level) {
    // 0x1012CC90 (displayHumanPointEvent) and 0x1012CE00 (displayZombiePointEvent): the points, the level
    // clamped to 0..5, the game flow's +0xFC and the two team names of the scoreboard manager
    // (DAT_1039713C, 0x64B377B9: +0x34 and +0x5C, the pair chosen by its +0x80 and +0x58). [I] The
    // campaign never gives it names (the multiplayer's), so both are empty
    level = level < 0 ? 0 : level > 5 ? 5 : level;
    const std::string a = numberWide(points), b = formatW(0x20, 0x1F, "%d", level);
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
    event(kDrcFirePlayer, "watchYourDRCEvent", {numberWide(0), std::string()});
    event(firePlayer_, "updatePlayerStatusEvent", {numberWide(0), numberWide(0), numberWide(0)});
    cctvLogShow(false, std::string());
    recapDisplay(0, 1);
    weaponDisplay(0);
    event(firePlayer_, "displaySkillEvent", {numberWide(0), std::string()});

    // 0x10130A70(0, 0, 0, 0): updateComboEvent (the third and fourth "+%d" of 0x1032E1E4 when not blank)
    event(firePlayer_, "updateComboEvent",
          {numberWide(0), formatW(0x20, 0x1F, "+%d", 0), std::string(), std::string(), std::string()});
    event(firePlayer_, "updateChronoTextEvent", {numberWide(0), std::string()});
    event(firePlayer_, "displayInfoScoreEvent", {numberWide(0), std::string()});
    pointEvent("displayHumanPointEvent", 0, 0);
    pointEvent("displayZombiePointEvent", 0, 0);
    dpadInventoryDisplay(0, 0, 0, 0, 0, 5, 5, 5, 5);
    event(firePlayer_, "displayDeadScreenMultiEvent", {numberWide(0), std::string(), std::string(), std::string()});

    // 0x10130B60(0, "", 1): updateScoreDeathmatchEvent (the scoreboard manager's name last)
    event(firePlayer_, "updateScoreDeathmatchEvent", {numberWide(0), std::string(), numberWide(1), std::string()});

    // updatePowerTimerEvent twice: (0, "1", 1, "1") and (0, "2", 1, "1") (L"1" 0x10318CF8, L"2" 0x10318CFC)
    event(firePlayer_, "updatePowerTimerEvent", {numberWide(0), "1", numberWide(1), "1"});
    event(firePlayer_, "updatePowerTimerEvent", {numberWide(0), "2", numberWide(1), "1"});
    recapHideAll(1);
    lootLogClear();  // 0x1012E070
    infoLogClear();  // 0x1012DF50

    // (+0x08 set: 0x1012D0A0(0), which does nothing with +0xDD clear)
    partsDelete();   // 0x1012E190
}

// The HUD's missions recap (Hud's 0x1012D9B0, 0x1012DA40, 0x1012ECC0, 0x1012F530): the mission
// manager's banners to the HUD movie (FIRe vt+0xC on the HUD's FIRe player, +4).
namespace {
void recapEvent(u32 player, const char* name, std::initializer_list<std::string> args) {
    if (!g_FIRe_FIRe_Interface) return;
    const char* argv[4] = {};
    u16 n = 0;
    for (const std::string& a : args) argv[n++] = a.c_str();
    g_FIRe_FIRe_Interface->eventCall(player, name, n, argv);
}

// The state's word (0x102FDC20 of it into a 0x104 buffer)
const char* stateWord(i32 state) {
    switch (state) {
        case 1:
            return "on";
        case 2:
            return "off";
        case 3:
            return "validate";
        case 4:
            return "offToutNu";
        default:
            return "";  // ([I] the original sends its buffer unwritten)
    }
}
}  // namespace

void Hud::recapDisplay(i32 a, i32 b) {
    // 0x1012ECC0 (L"%d" 0x10319260, L"1" 0x10318CF8)
    recapEvent(firePlayer_, "displayRecapEvent", {formatW(8, 7, "%d", a), "1", "MAIN MISSION", formatW(8, 7, "%d", b)});
}

void Hud::recapHideAll(u8 v) {
    // 0x1012F530
    recapEvent(firePlayer_, "hideAllRecapEvent", {formatW(8, 7, "%d", i32(v))});
}

void Hud::recapSubDisplay(const std::string& text, i32 state) {
    // 0x1012D9B0
    recapEvent(firePlayer_, "displayRecapSubEvent", {stateWord(state), text});
}

void Hud::recapObjectiveDisplay(const std::string& text, i32 state) {
    // 0x1012DA40
    recapEvent(firePlayer_, "displayRecapObjectiveEvent", {stateWord(state), text});
}

// The HUD's CCTV log (Hud's 0x1012E9A0): the resources manager's notice that the areas'
// resources were dealt again (docs/gameplay/loot.md 8), to the HUD movie (FIRe vt+0xC on the HUD's
// FIRe player, +4).
void Hud::cctvLogShow(bool shown, const std::string& text) {
    // 0x1012E9A0: displayCCTVLogEvent(L"%d" 0x10319260 of shown, the text)
    if (!g_FIRe_FIRe_Interface) return;
    const std::string flag = formatW(8, 7, "%d", i32(shown));
    const char* argv[2] = {flag.c_str(), text.c_str()};
    g_FIRe_FIRe_Interface->eventCall(firePlayer_, "displayCCTVLogEvent", 2, argv);
}

}  // namespace Rabbids
