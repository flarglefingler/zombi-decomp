#include "rabbids/hud/hud.h"

#include "rabbids/hud/fire_manager.h"
#include "rabbids/hud/hud_crosshair.h"
#include "rabbids/hud/hud_drc.h"
#include "rabbids/hud/hud_element.h"
#include "rabbids/hud/hud_hit_screen.h"
#include "rabbids/interfaces.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/hud/string_format.h"
#include "rabbids/string_struct.h"

namespace rabbids {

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
    g_FIRe_FIRe_Interface->zd_EventCall(player, name, n, argv);
}
}  // namespace

zd_Hud::zd_Hud(u32 player, u32 firePlayer) : player_(player), firePlayer_(firePlayer) {}

zd_Hud::~zd_Hud() { partsDelete(); }

void zd_Hud::partsDelete() {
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

void zd_Hud::infoLogClear() {
    // 0x1012DF50: the same for the info messages
    event(firePlayer_, "DisplayLogInfoMessageEvent", {number(0)});
    infoTimer_ = -1;
}

void zd_Hud::init() {
    // 0x1012F690
    reset_ = false;
    lootLogClear();
    infoLogClear();
    partsDelete();
    crosshairs_[0] = std::make_unique<zd_Viseur>(kFlag12 ? "viseur_wiiMote_1" : "viseur0", firePlayer_);
    crosshairs_[1] = std::make_unique<zd_Viseur>(kFlag12 ? "viseur_wiiMote_2" : "viseur1", firePlayer_);
    crosshairs_[2] = std::make_unique<zd_Viseur>("viseur2", firePlayer_);
    crosshairs_[3] = std::make_unique<zd_ViseurDouble>("viseur3", "viseur3Sub", firePlayer_);
    crosshairs_[4] = std::make_unique<zd_Crosshair>(firePlayer_);
    crosshairs_[5] = std::make_unique<zd_Viseur>("viseur2", firePlayer_);

    // +0xD8, the GamePad's part (0x10128A30 with FIRe's player), only with +0xDD
    if (drcHud_) drcPart_ = std::make_unique<zd_HudDrc>(firePlayer_);
    hitScreen_ = std::make_unique<zd_HudHitScreen>("hitScreen", 2, firePlayer_);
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

    for (size_t i = 0; i < 10; i++) elements_[i] = std::make_unique<zd_HudElement>(kElements[i], firePlayer_);
    initDone_ = true;
}

void zd_Hud::start() {
    // 0x1012CF70
    if (!reset_ && drcHud_ && g_FIRe_FIRe_Interface) {
        // The GamePad's movies on its display (vt+0x4C)
        if (drcMode_) {
            g_FIRe_FIRe_Interface->zd_PlayerDisplaySet(0, 2);
        } else {
            g_FIRe_FIRe_Interface->zd_PlayerDisplaySet(2, 2);
            g_FIRe_FIRe_Interface->zd_PlayerDisplaySet(1, 2);
            g_FIRe_FIRe_Interface->zd_PlayerDisplaySet(5, 2);
        }
    }

    if (!initDone_) return;  // [I] (the DLL has no check: init always ran before)
    hitScreen_->elementCreate();
    for (auto& e : elements_) e->elementCreate();

    // The two logs' containers shown unless they are already (vt+0x90)
    for (size_t i : {size_t(2), size_t(3)}) {
        zd_HudElement& e = *elements_[i];
        const bool visible =
            g_FIRe_FIRe_Interface && g_FIRe_FIRe_Interface->isMovieElementVisible(e.player(), e.element());

        if (!visible || (e.flags() & 2) || !(e.flags() & 1)) e.flagsSet(e.flags() | 3);
    }

    for (auto& c : crosshairs_) c->elementCreate();

    // The GamePad's part's start (+0xD8, 0x1012C310)
    if (drcPart_) drcPart_->start();
}

void zd_Hud::update(f32 dt) {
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
        zd_HudElement& m = *elements_[kRebirthMessage];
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

void zd_Hud::rebirthLogSend() {
    // 0x1012FD00(1)
    PlayerManager* pm = PlayerManager::instance();
    const zd_Player* player = pm ? pm->player(0) : nullptr;  // 0x102DBCF0(0), slot +0x10C8
    if (!player || player->state != 0 || !player->actor) return;  // 0x102DB610(.., 4)

    // The slot's DNA copy (+0x3D0, 0x101BE800's from the save's player state)
    const reflx::View dna = player->dna();
    const i32 s = i32(player->playTime);  // cvttsd2si of +0x448
    const std::string time = zd_FormatW(0x10, 0xF, "%02d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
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
        zd_HudElement& m = *elements_[kRebirthMessage];
        m.visibleSet(true);  // 0x10098A80(1)
        if (m.frame() != 2 || !(m.flags() & 4)) {
            m.flagsSet(m.flags() | 0xC);
            m.frameSet(2);
        }

        rebirthShown_ = true;
    }
}

void zd_Hud::weaponDisplay(u8 shown) {
    // 0x1012EFE0
    event(firePlayer_, "displayWeaponEvent", {zd_FormatW(8, 7, "%d", i32(shown))});
}

void zd_Hud::mountedWeaponDisplay(i32 ammunition, i32 magazineSize, bool overheated) {
    // 0x10130DB0's mounted-gun branch. 0x10130FD0 maps weapon 10 to icon 21;
    // the count goes in the fifth argument, coloured by empty/full/part-filled.
    const char* color = ammunition == 0 ? "#CC0000" : ammunition == magazineSize ? "#99FF00" : "#FFFFFF";
    const std::string count = zd_FormatW(32, 31, "<font color=\"%s\">%.2d</font>", color, ammunition);
    event(firePlayer_, "updateWeaponEvent", {"21", "", "0", overheated ? "1" : "0", count, "00"});
}

void zd_Hud::fadeDisplay(i32 on) {
    // 0x1012EC70 (the whole argument, unlike 0x1012EFE0's byte)
    event(firePlayer_, "displayFadeEvent", {zd_FormatW(8, 7, "%d", on)});
}

void zd_Hud::dpadInventoryDisplay(i32 a, i32 b, i32 c, i32 d, i32 e, i32 f, i32 g, i32 h, i32 i) {
    // 0x1012EB30
    event(firePlayer_, "displayDpadInventoryEvent",
          {zd_FormatW(8, 7, "%d", a), zd_FormatW(8, 7, "%d", f), zd_FormatW(8, 7, "%d", g), zd_FormatW(8, 7, "%d", h),
           zd_FormatW(8, 7, "%d", i), zd_FormatW(0x20, 0x1F, "%.2d", b), zd_FormatW(0x20, 0x1F, "%.2d", c),
           zd_FormatW(0x20, 0x1F, "%.2d", d), zd_FormatW(0x20, 0x1F, "%.2d", e)});
}

void zd_Hud::hitScreenAlphaSet(f32 a) {
    // 0x1012FCB0
    if (hitScreen_) hitScreen_->alphaSet(a);
}

void zd_Hud::hitScreenVisibleSet(bool v) {
    // 0x1012FCD0
    if (hitScreen_) hitScreen_->visibleSet(v);
}

bool zd_Hud::isDrc() const {
    PlayerManager* pm = PlayerManager::instance();
    const zd_Player* p = pm ? pm->slot(firePlayer_ == 4 ? 0 : 1) : nullptr;
    return p ? p->type == 4 : true;
}

void zd_Hud::activeTextSet(bool show, const std::string& text, i32 icon) {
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

void zd_Hud::activeTextSend(i32 visible, bool keep) {
    // 0x1012EEE0
    if (!keep) visible = 2;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !fire->zd_PlayerMovieLoaded(firePlayer_) || !fire->zd_MovieRunGet(firePlayer_)) return;
    event(firePlayer_, "displayActiveTextEvent",
          {number(visible), number(isDrc() ? 1 : 0), slots_[0], slots_[1], slots_[2], slots_[3]});
    dirty_ = false;
}

bool zd_Hud::activeTextEmpty() const {
    for (const std::string& s : slots_)
        if (!s.empty()) return false;
    return true;
}

i32 zd_Hud::icon(i32 type, i32 action, i32 press) {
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

}  // namespace rabbids
