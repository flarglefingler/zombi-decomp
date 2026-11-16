// rabbids::APPCharacterID: the identity card of the current survivor. docs/gameplay/character_id.md.
#include "Rabbids/UserInterface/GamePad/app_character_id.h"

#include <string>

#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/UserInterface/Hud/string_format.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/Inventory/inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

namespace rabbids {

namespace {

constexpr u32 kPlayer = 2;  // HUD_COMMANDER

}  // namespace

void APPCharacterID::reset() {
    // 0x1021D720
    DRCApplication::reset();  // 0x101CF890
    ready_ = false;
}

bool APPCharacterID::ready() {
    // 0x1021D320 (its 0x102DB5C0, the players list's first active player's actor, is read into a
    // local nothing uses)
    if (!DRCApplication::ready()) return false;
    PlayableActor* actor = player_ ? player_->actor : nullptr;  // (+0x98's +0x44, vt+0x12C)
    if (!actor || !actor->inventory()) return false;               // (its +0xDB0)
    Hud* hud = gameHud();                                     // 0x100241F0
    if (!hud) return false;
    hudDrc_ = hud->drcPart();  // (+0xD8)
    if (!hudDrc_) return false;
    manager_ = DRCManager::instance();  // (the AI manager's +0x5C)

    return manager_ != nullptr;
}

void APPCharacterID::cardSend(const std::string& name, const std::string& job, const std::string& age,
                              const std::string& sex, u32 score, u32 kills, u32 deaths, u32 best) const {
    // 0x1021D3C0: the name copied (wcscpy_s into 0x100) and cut at its first space, the first part
    // the first name and the rest the last; without a space both the whole name
    std::string first = name, last = name;
    if (const size_t space = name.find(' '); space != std::string::npos) {
        first = name.substr(0, space);
        last = name.substr(space + 1);
    }

    const std::string scoreText = formatW(8, 7, "%d", i32(score));
    const std::string killsText = formatW(8, 7, "%d", i32(kills));
    const std::string survivor = formatW(8, 7, "%d", i32(deaths + 1));
    const std::string bestText = formatW(0x20, 0x1F, "%d", i32(best));
    const char* argv[9] = {first.c_str(),     last.c_str(),      job.c_str(),      age.c_str(),     sex.c_str(),
                           scoreText.c_str(), killsText.c_str(), survivor.c_str(), bestText.c_str()};

    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) fire->eventCall(kPlayer, "setCharacterIDEvent", 9, argv);
}

void APPCharacterID::activeSet(bool on) {
    // 0x1021D4E0
    DRCApplication::activeSet(on);  // 0x101CF350
    if (!on || !player_) return;
    const Universe* universe = Universe::instance();
    const PlayerManager* pm = PlayerManager::instance();  // (DAT_103952F4)
    if (!universe || !pm) return;

    // The profile's best score (the universe's +0xC70: its player's stats.highScore) and the game
    // player's score (0x1019A170: +0x458), the greater the best
    const u32 high = universe->saves().profileHighScore();
    const u32 score = player_->score;

    // The game player's identity (+0x3D0, 0x101BE800's copy of the save's PlayerDna): its name
    // (0x102DA810), job (0x102DA720), age (0x102DA650) and sex (0x102DA680)
    const reflx::View dna = player_->dna();
    cardSend(pm->survivorName(dna), pm->survivorJob(dna), PlayerManager::survivorAge(dna), pm->survivorSex(dna), score,
             player_->kills, player_->deaths, score < high ? high : score);
    if (manager_) manager_->elementsShow(this);  // 0x102AF880
}

void APPCharacterID::update(f32 dt) {
    // 0x1021D5E0
    if (!ready_) {
        ready_ = ready();  // vt+0x80
        if (!ready_) return;
    }

    iconsUpdate();  // vt+0x64 (the base's, 0x101CF600)
    if (!on_ && !(manager_ && manager_->askedIs(type_))) return;  // 0x102ABF60
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire || !manager_) return;

    // The carousel's slide (0x102AAF80: 1): dps_character_id (the manager's +0x6B8) at 0
    fire->movieElementSetPosXY(kPlayer, manager_->characterIdElement(), 0.0f, (1.0f - 1.0f) * 480.0f);

    // The time survived (the game player's +0x448, truncated): dps_time_survived (+0x6BC)
    const i32 s = player_ ? i32(player_->playTime) : 0;
    const std::string time = formatW(0x10, 0xF, "%02d:%02d:%02d", s / 3600, (s / 60) % 60, s % 60);
    fire->movieElementSetText(kPlayer, manager_->timeSurvivedElement(), time.c_str());  // vt+0x80
}

}  // namespace rabbids
