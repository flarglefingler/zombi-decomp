// rabbids::APPWeaponLevel: the weapons' handling skills and the HUD's weapon level notice.
// docs/gameplay/weapon_level.md.
#include "Rabbids/UserInterface/GamePad/app_weapon_level.h"

#include <string>
#include <vector>

#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Hud/string_format.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"
#include "Rabbids/Library/string_struct.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 2;  // HUD_COMMANDER

void event(const char* name, const std::vector<std::string>& args) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    fire->eventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

std::string number(i32 v) { return formatW(0x20, 0x1F, "%d", v); }

// The players list's menu bank (+0x1000), a file's entry, sub-entry 0
std::string menuText(i32 file, i32 rank) {
    const PlayerManager* pm = PlayerManager::instance();
    StringStruct s;
    s.owner = pm ? pm->localizationMenuBank() : 0;
    s.txtRank = file;
    s.txdRank = rank;
    s.subRank = 0;

    return s.text();
}

// The six handling categories' names: the menu bank's file 3 (0x1033DEE4)
constexpr i32 kCategoryNames[6] = {0x13, 0x16, 0x14, 0x17, 0x15, 0x61};

}  // namespace

APPWeaponLevel::APPWeaponLevel(const reflx::View& values) : DRCApplication(values) {
    stepAlmost_ = values.u32Field("step_Almost").value_or(0);
}

void APPWeaponLevel::reset() {
    // 0x10210400
    DRCApplication::reset();  // 0x101CF890
    ready_ = false;
    noticeDelay_ = 0;
}

bool APPWeaponLevel::ready() {
    // 0x1020FD50 (its 0x102DB5C0, the players list's first active player's actor, is read into a
    // local nothing uses)
    if (!DRCApplication::ready()) return false;
    PlayableActor* actor = player_ ? player_->actor : nullptr;  // (+0x98's +0x44, vt+0x12C)
    if (!actor || !actor->inventory()) return false;               // (its +0xDB0)
    Hud* hud = gameHud();                                     // 0x100241F0
    if (!hud) return false;
    hudDrc_ = hud->drcPart();  // (+0xD8)

    return hudDrc_ != nullptr;
}

void APPWeaponLevel::lineSend(i32 category, const std::string& name, i32 level, i32 progress) const {
    // 0x10210210
    event("updateWeaponLevelEvent",
          {number(category), name, number(category), number(level), number(progress), number(i32(stepAlmost_))});
}

void APPWeaponLevel::activeSet(bool on) {
    // 0x10210040
    DRCApplication::activeSet(on);  // 0x101CF350
    if (!on) return;
    if (manager_) manager_->elementsShow(this);  // 0x102AF880
    for (i32 i = 0; i < 6; i++) {
        // The game player's level (0x1019ABE0) and kills to the next (0x1019AC20) in the category
        const i32 level = player_ ? i32(player_->weaponLevel(u32(i))) : 0;
        const i32 progress = player_ ? player_->weaponProgress(u32(i)) : -1;
        lineSend(i, menuText(3, kCategoryNames[i]), level, progress);
    }
}

void APPWeaponLevel::levelNotice(i32 shown, i32 category, i32 level, i32 kind, f32 delay) {
    // 0x10210140
    if (shown == noticeShown_ && category == noticeCategory_ && level == noticeLevel_) {
        if (kind == noticeKind_) {
            if (delay - 1e-07f < 0.0f) delay = 1e-07f;
            if (delay - noticeDelay_ < 0.0f) noticeDelay_ = delay;
            return;
        }

        if (0.0f < noticeDelay_) return;
    } else {
        noticeLevel_ = level;
        noticeShown_ = shown;
        noticeCategory_ = category;
    }

    noticeKind_ = kind;
    if (delay <= 0.0f) delay = 1e-07f;
    noticeDelay_ = delay;
}

void APPWeaponLevel::noticeSend(i32 shown, i32 category, i32 level, i32 kind) const {
    // 0x1020FDE0
    PlayableActor* actor = player_ ? player_->actor : nullptr;  // (+0x98's +0x44, vt+0x12C)
    if (kind == 2 && actor) {
        // A level gained: the DRC manager's sound helper's (+0x410) item 0x18 at the game player's
        // camera (0x100DF330(4), 0x1003A180), only when the actor has that camera, and with the HUD's
        // GamePad part, the loot log's line
        if (manager_ && player_->camera()) manager_->soundPlay(0x18);
        Hud* hud = gameHud();
        if (hud && hud->drcPart()) {
            const std::string text =
                formatW(0x80, 0x7F, "%s %s %d", menuText(7, 0x23).c_str(), menuText(7, 0x24).c_str(), level);
            hud->lootAdd(text, 8, -1, 1);  // 0x1012D4C0
        }
    }

    event("displayHUDWeaponLevelEvent", {number(shown), number(category), number(level), number(kind)});
}

void APPWeaponLevel::update(f32 dt) {
    // 0x102102F0
    if (!ready_) {
        ready_ = ready();  // vt+0x80
        if (!ready_) return;
    }

    iconsUpdate();  // vt+0x64 (the base's, 0x101CF600)
    if (on_ || (manager_ && manager_->askedIs(type_))) {  // 0x102ABF60
        // The carousel's slide (0x102AAF80: 1): dps_application_weapon_level (the manager's +0x6A0)
        // at 0, 1 − 1 (no × 480 here)
        if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface; fire && manager_)
            fire->movieElementSetPosXY(kPlayer, manager_->weaponLevelElement(), 0.0f, 1.0f - 1.0f);
    }

    if (0.0f < noticeDelay_) {
        noticeDelay_ = noticeDelay_ - dt;
        if (noticeDelay_ <= 0.0f) noticeSend(noticeShown_, noticeCategory_, noticeLevel_, noticeKind_);
    }
}

}  // namespace rabbids
