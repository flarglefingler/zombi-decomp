#include "Rabbids/UserInterface/GamePad/DrcSmallApps.h"

#include <string>
#include <vector>

#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/UserInterface/Hud/HudElement.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/Inventory.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"

// DrcSmallApps (source): two small GamePad applications of the backpack's carousel, both drawn on FIRe's player 2
// (HUD_COMMANDER). rabbids::APPCharacterID (the DRC manager's application 22, "MY ID CARD") shows the identity card
// and the time survived of the current survivor; rabbids::APPWeaponLevel (application 23, "MY SKILLS") shows the six
// weapon handling categories and sends the HUD's "level gained" notice. Each part below says which class it is.
// Was: APPCharacterID.cpp, APPWeaponLevel.cpp.
// Specified in docs/gameplay/character_id.md and docs/gameplay/weapon_level.md; the loot log's line in
// docs/gameplay/loot.md; the key guide and the carousel in docs/gameplay/inventory.md.

namespace Rabbids {

namespace {

constexpr u32 kPlayer = 2;  // HUD_COMMANDER, FIRe's player the GamePad's screen is drawn on

// The sizes of the wide buffers formatW fills (the size, then the characters kept, one less): the "%d" of the card's
// counts and of the weapon level's numbers 8 / 7, the numbers 0x20 / 0x1F, the clock's text 0x10 / 0xF, the loot log's
// line 0x80 / 0x7F
constexpr size_t kCountSize = 8;
constexpr size_t kCountChars = 7;
constexpr size_t kNumberSize = 0x20;
constexpr size_t kNumberChars = 0x1F;
constexpr size_t kClockSize = 0x10;
constexpr size_t kClockChars = 0xF;
constexpr size_t kLogLineSize = 0x80;
constexpr size_t kLogLineChars = 0x7F;

// How many strings the card's event carries (the first name, the last name, the job, the age, the sex, the score,
// the kills, the survivor's number and the best score) and the clock's parts
constexpr u16 kCardArgumentCount = 9;
constexpr i32 kSecondsPerHour = 3600;
constexpr i32 kSecondsPerMinute = 60;

// [I] The y offset of one carousel slide (0x102AAF80's slide 1 times it): 480, the height of the GamePad's screen
constexpr f32 kCarouselSlideStep = 480.0f;

// The handling skills: the six categories, the menu bank's file of their names (0x1033DEE4: file 3) and the file of
// the loot log's texts (file 7)
constexpr i32 kCategoryCount = 6;
constexpr i32 kMenuFileCategoryNames = 3;
constexpr i32 kMenuFileLogTexts = 7;
constexpr i32 kLevelGainedText = 0x23;  // the loot log's "<file 7 0x23> <0x24> <level>": first word
constexpr i32 kLevelGainedLabel = 0x24;  // and its second word

// The notice's kinds (displayHUDWeaponLevelEvent's fourth argument): 1 "almost" (step_Almost), 2 a level gained
constexpr i32 kNoticeKindLevelGained = 2;

// The level gained's reactions: the DRC manager's sound item at the game player's camera (0x1003A180) and the loot
// log's kind 8 line (0x1012D4C0)
constexpr i32 kLevelGainedSoundItem = 0x18;
constexpr i32 kLootLogKindLevelGained = 8;

// The notice's delay is never below this (a delay of 0 or less is taken as it)
constexpr f32 kShortestNoticeDelay = 1e-07f;

}  // namespace

// rabbids::APPCharacterID: the identity card of the current survivor. docs/gameplay/character_id.md.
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
    if (!actor || !actor->inventory()) return false;           // (its +0xDB0)
    Hud* hud = gameHud();                                       // 0x100241F0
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
    std::string firstName = name;
    std::string lastName = name;
    if (const size_t space = name.find(' '); space != std::string::npos) {
        firstName = name.substr(0, space);
        lastName = name.substr(space + 1);
    }

    const std::string scoreText = formatW(kCountSize, kCountChars, "%d", i32(score));
    const std::string killsText = formatW(kCountSize, kCountChars, "%d", i32(kills));
    const std::string survivorNumber = formatW(kCountSize, kCountChars, "%d", i32(deaths + 1));
    const std::string bestText = formatW(kNumberSize, kNumberChars, "%d", i32(best));
    const char* argv[kCardArgumentCount] = {
        firstName.c_str(), lastName.c_str(),       job.c_str(),     age.c_str(), sex.c_str(), scoreText.c_str(),
        killsText.c_str(), survivorNumber.c_str(), bestText.c_str()};

    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface)
        fire->eventCall(kPlayer, "setCharacterIDEvent", kCardArgumentCount, argv);
}

void APPCharacterID::activeSet(bool on) {
    // 0x1021D4E0
    DRCApplication::activeSet(on);  // 0x101CF350
    if (!on || !player_) return;
    const Universe* universe = Universe::instance();
    const PlayerManager* playerManager = PlayerManager::instance();  // (DAT_103952F4)
    if (!universe || !playerManager) return;

    // The profile's best score (the universe's +0xC70: its player's stats.highScore) and the game
    // player's score (0x1019A170: +0x458), the greater the best
    const u32 highScore = universe->saves().profileHighScore();
    const u32 score = player_->score;

    // The game player's identity (+0x3D0, 0x101BE800's copy of the save's PlayerDna): its name
    // (0x102DA810), job (0x102DA720), age (0x102DA650) and sex (0x102DA680)
    const reflx::View dna = player_->dna();
    cardSend(playerManager->survivorName(dna), playerManager->survivorJob(dna), PlayerManager::survivorAge(dna),
             playerManager->survivorSex(dna), score, player_->kills, player_->deaths,
             score < highScore ? highScore : score);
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
    fire->movieElementSetPosXY(kPlayer, manager_->characterIdElement(), 0.0f, (1.0f - 1.0f) * kCarouselSlideStep);

    // The time survived (the game player's +0x448, truncated): dps_time_survived (+0x6BC)
    const i32 seconds = player_ ? i32(player_->playTime) : 0;
    const std::string timeText =
        formatW(kClockSize, kClockChars, "%02d:%02d:%02d", seconds / kSecondsPerHour,
                (seconds / kSecondsPerMinute) % kSecondsPerMinute, seconds % kSecondsPerMinute);

    fire->movieElementSetText(kPlayer, manager_->timeSurvivedElement(), timeText.c_str());  // vt+0x80
}

// rabbids::APPWeaponLevel: the weapons' handling skills and the HUD's weapon level notice.
// docs/gameplay/weapon_level.md.
namespace {

void event(const char* name, const std::vector<std::string>& args) {
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (!fire) return;
    std::vector<const char*> argv;
    for (const std::string& arg : args) argv.push_back(arg.c_str());
    fire->eventCall(kPlayer, name, u16(argv.size()), argv.data());  // vt+0xC
}

std::string number(i32 value) { return formatW(kNumberSize, kNumberChars, "%d", value); }

// The players list's menu bank (+0x1000), a file's entry, sub-entry 0
std::string menuText(i32 file, i32 rank) {
    const PlayerManager* playerManager = PlayerManager::instance();
    StringStruct text;
    text.owner = playerManager ? playerManager->localizationMenuBank() : 0;
    text.txtRank = file;
    text.txdRank = rank;
    text.subRank = 0;

    return text.text();
}

// The six handling categories' names: the menu bank's file 3 (0x1033DEE4), the entry of each category in order
constexpr i32 kCategoryNames[kCategoryCount] = {0x13, 0x16, 0x14, 0x17, 0x15, 0x61};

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
    if (!actor || !actor->inventory()) return false;           // (its +0xDB0)
    Hud* hud = gameHud();                                       // 0x100241F0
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
    for (i32 category = 0; category < kCategoryCount; category++) {
        // The game player's level (0x1019ABE0) and kills to the next (0x1019AC20) in the category
        const i32 level = player_ ? i32(player_->weaponLevel(u32(category))) : 0;
        const i32 progress = player_ ? player_->weaponProgress(u32(category)) : -1;
        lineSend(category, menuText(kMenuFileCategoryNames, kCategoryNames[category]), level, progress);
    }
}

void APPWeaponLevel::levelNotice(i32 shown, i32 category, i32 level, i32 kind, f32 delay) {
    // 0x10210140
    if (shown == noticeShown_ && category == noticeCategory_ && level == noticeLevel_) {
        if (kind == noticeKind_) {
            if (delay - kShortestNoticeDelay < 0.0f) delay = kShortestNoticeDelay;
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
    if (delay <= 0.0f) delay = kShortestNoticeDelay;
    noticeDelay_ = delay;
}

void APPWeaponLevel::noticeSend(i32 shown, i32 category, i32 level, i32 kind) const {
    // 0x1020FDE0
    PlayableActor* actor = player_ ? player_->actor : nullptr;  // (+0x98's +0x44, vt+0x12C)
    if (kind == kNoticeKindLevelGained && actor) {
        // A level gained: the DRC manager's sound helper's (+0x410) item 0x18 at the game player's
        // camera (0x100DF330(4), 0x1003A180), only when the actor has that camera, and with the HUD's
        // GamePad part, the loot log's line
        if (manager_ && player_->camera()) manager_->soundPlay(kLevelGainedSoundItem);
        Hud* hud = gameHud();
        if (hud && hud->drcPart()) {
            const std::string text =
                formatW(kLogLineSize, kLogLineChars, "%s %s %d", menuText(kMenuFileLogTexts, kLevelGainedText).c_str(),
                        menuText(kMenuFileLogTexts, kLevelGainedLabel).c_str(), level);

            hud->lootAdd(text, kLootLogKindLevelGained, -1, 1);  // 0x1012D4C0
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

    iconsUpdate();                                         // vt+0x64 (the base's, 0x101CF600)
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

}  // namespace Rabbids
