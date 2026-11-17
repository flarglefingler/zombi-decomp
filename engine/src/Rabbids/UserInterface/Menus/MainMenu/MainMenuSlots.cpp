// The save-slot screen of the PC menus (menu state 0x1A, kSlots; docs/gameplay/flow/front_end.md).
// It shows the two slots of the save file side by side and lets the player pick one: slot 0 holds the normal game
// (a Chicken or a Standard one), slot 1 the Survival game. Per slot it sends the mode, the playtime, the date and the
// score to the HUD_MENU movie as one displaySaveScreenEvent (slotsShow, 0x10008830 -> 0x10009D50), reads the menu
// input (slotsUpdate, 0x101A79A0), and handles the popups on top of it: the delete confirmation, the Chicken /
// Standard choice for a new normal game and the "erase the finished game?" question. A confirmed slot goes through
// slotChosen: a new game's profile or the saved game's read is asked of the SaveManager, then the menu fades to the
// ready or the continue state.
// Was: main_menu_slots.cpp (the MainMenu methods slotsEnter, slotsShow, slotChosen and slotsUpdate).
// Specified in docs/gameplay/flow/front_end.md.

#include <cstdio>

#include "Rabbids/UserInterface/Menus/MainMenu/MainMenu.h"

#include "Rabbids/UserInterface/Menus/MainMenu/MenuControls.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

namespace Rabbids {

namespace {
constexpr f32 kSlotTransition = 0.3f;  // 0x3E99999A
constexpr u32 kNightmare = 0xADD199BF;  // M00_Nightmare

// 0x101AFEE0(M00_Nightmare, map 0x68, single player): the map the chosen game loads
constexpr i32 kNightmareMap = 0x68;

// The two slots of the save file
constexpr i32 kNormalSlot = 0;
constexpr i32 kSurvivalSlot = 1;
constexpr u32 kSlotCount = 2;

// The FIRe players of the two menu movies: HUD_MENU and its DRC (GamePad) companion HUD_MENU_COMMANDER
constexpr u32 kSlotsHudMenuPlayer = 8;
constexpr u32 kSlotsHudCommanderPlayer = 7;

// The events the page queues or posts on the menu's machine (0x101A16C0's transitions)
constexpr i32 kEventToTop = 7;       // back to the top menu
constexpr i32 kEventToReady = 6;     // a new game: the ready state
constexpr i32 kEventToContinue = 8;  // a saved game: the continue's wait
constexpr i32 kEventSlotErase = 9;   // the erase's wait

// The menu cues (menuSound's items)
constexpr i32 kSlotsCueMove = 0;
constexpr i32 kSlotsCueConfirm = 2;
constexpr i32 kSlotsCueBack = 3;
constexpr i32 kCueOutgameCamera = 6;  // the outgame camera's transition to the top menu

// The outgame camera's transition to the top menu (0x101A79A0's back)
constexpr i32 kOutgameTopTransition = 4;

// The flags a menu cue passes to SND_Play (0x100099F0: 0xFFFFFFFF)
constexpr i64 kCueFlags = i64(0xFFFFFFFFu);

// 0x101A8580: the sound parameter set on the menu's music (the AI table's SND_InstanceParamSet) and its value here
constexpr i32 kMusicParameter = 0xA9;
constexpr f32 kMusicParameterOnSlots = 2.0f;

// 0x10009A60's device mask with every device set
constexpr u32 kAllInputDevices = 0xFFFF;

// The loading bank's items played when a game is chosen (0x10191F50)
constexpr i32 kLoadingItemChicken = 0xF;
constexpr i32 kLoadingItemStandard = 10;

// The slot's mode for the save screen's movie (0x10009480)
constexpr i32 kModeEmpty = 1;
constexpr i32 kModeInProgress = 2;
constexpr i32 kModeCompleted = 3;           // a completed game, or a Survival survivor's
constexpr i32 kModeChickenOrLost = 4;       // a game in Chicken, or a lost Survival game
constexpr i32 kModeChickenCompleted = 5;    // a completed Chicken game

// The menu bank's text ranks the screen uses (menuText), with the words they hold where the comments know them
constexpr i32 kTextEmpty = 0x14;                // "Empty"
constexpr i32 kTextPlaytime = 0x25;             // "Playtime"
constexpr i32 kTextLastSave = 0x12;             // "Last Save"
constexpr i32 kTextBestSurvivorScore = 0x28;    // "Best Survivor Score"
constexpr i32 kTextSurvivorsPlayed = 0xA7;      // "Survivors Played"
constexpr i32 kTextSurvivorPlayed = 0xA8;       // "Survivor Played" (under two)
constexpr i32 kTextNormalBanner = 0xA1;         // "In NORMAL mode, ..."
constexpr i32 kTextSurvivalBanner = 0xA2;       // "In SURVIVAL mode, ..."
constexpr i32 kTextDelete = 0x19;               // DELETE
constexpr i32 kTextAreYouSure = 0x1A;           // "ARE YOU SURE?"
constexpr i32 kSlotsTextYes = 0x53;                  // [I] the popups' first button (Yes: it erases)
constexpr i32 kSlotsTextNo = 0x54;                   // [I] the popups' second button (No)
constexpr i32 kTextGameCompleted = 0x103;       // "This game has been completed"
constexpr i32 kTextGameOver = 0x106;            // "This game is over" (a dead survivor's)
constexpr i32 kTextChickenButton = 0xAB;        // [I] the difficulty popup's first button (Chicken)
constexpr i32 kTextStandardButton = 0xAC;       // [I] its second button (Standard)
constexpr i32 kTextStandardDescription = 0xAE;  // "Standard: survival as it should be."
constexpr i32 kTextChickenDescription = 0x122;  // "Chicken: for newbie survivors."

// [I] The caption under each slot, by its mode (0x10009D50: the ranks are the DLL's, the readings are from the use)
constexpr i32 kTextNormalCompleted = 0xA3;       // slot 0 in mode 3
constexpr i32 kTextNormalChicken = 0xAF;         // slot 0 in mode 4
constexpr i32 kTextNormalChickenCompleted = 0xB0;  // slot 0 in mode 5
constexpr i32 kTextNormalOther = 0xF;            // slot 0 in the other modes
constexpr i32 kTextSurvivalSurvivor = 0xA5;      // slot 1 in mode 3
constexpr i32 kTextSurvivalLost = 0xA4;          // slot 1 in mode 4
constexpr i32 kTextSurvivalOther = 0x10;         // slot 1 in the other modes

// displaySaveScreenEvent's 20 strings (0x10009D50), by place
constexpr size_t kSaveScreenStrings = 20;
constexpr size_t kStringShown = 0;
constexpr size_t kStringOnlineSkin = 1;
constexpr size_t kStringSelectedRow = 2;
constexpr size_t kStringBanner = 3;
constexpr size_t kStringNormalMode = 4;
constexpr size_t kStringSurvivalMode = 5;
constexpr size_t kStringNormalPlaytime = 6;
constexpr size_t kStringNormalDate = 7;
constexpr size_t kStringSurvivors = 8;
constexpr size_t kStringSurvivalPlaytime = 9;
constexpr size_t kStringSurvivalDate = 10;
constexpr size_t kStringSurvivalScore = 11;
constexpr size_t kStringBackStyle = 12;
constexpr size_t kStringBackLabel = 13;
constexpr size_t kStringOkStyle = 14;
constexpr size_t kStringOkLabel = 15;
constexpr size_t kStringDeleteStyle = 16;
constexpr size_t kStringDeleteLabel = 17;
constexpr size_t kStringNormalCaption = 18;
constexpr size_t kStringSurvivalCaption = 19;

// The playtime and the date, as text (0x10009520)
constexpr size_t kTextBufferSize = 160;
constexpr i32 kSecondsPerHour = 3600;
constexpr i32 kSecondsPerMinute = 60;

SaveManager* saves() {
    Universe* universe = Universe::instance();
    return universe ? &universe->saves() : nullptr;
}

// 0x10009480: the slot's mode for the movie: 1 empty, 2 a game in progress, 4 one in Chicken
// (easyMode, +6) or a lost Survival game, 3 a completed game or a Survival survivor's, 5 a completed
// Chicken game ([I] the packages' check 0x10007150, ai::EngineInterface vt+0x80 for each, taken as
// installed)
i32 mode(const SaveManager::SlotInfo& slot) {
    if (!slot.present) return kModeEmpty;
    if (!slot.gameover) return slot.easyMode ? kModeChickenOrLost : kModeInProgress;
    if (slot.survivorMode) return slot.dead ? kModeCompleted : kModeChickenOrLost;

    return slot.easyMode ? kModeChickenCompleted : kModeCompleted;
}

std::string playtime(const SaveManager::SlotInfo& slot) {
    // 0x10009520(slot, 1): "Playtime hh:mm:ss", "Empty" (0x14) without a record (0x11F when corrupt)
    if (!slot.present) return menuText(kTextEmpty);

    const i32 seconds = i32(slot.playTime);
    char text[kTextBufferSize];
    std::snprintf(text, sizeof(text), "%s %02d:%02d:%02d", menuText(kTextPlaytime).c_str(), seconds / kSecondsPerHour,
                  (seconds / kSecondsPerMinute) % kSecondsPerMinute, seconds % kSecondsPerMinute);

    return text;
}

std::string date(const SaveManager::SlotInfo& slot, const char* none) {
    // 0x10009520(slot, 2): "Last Save yyyy-mm-dd hh:mm:ss"; slot 0 empty "", slot 1 "NOPE"
    if (!slot.present) return none;

    // Each field is cut to its width (the year to four digits, the others to two)
    char text[kTextBufferSize];
    std::snprintf(text, sizeof(text), "%s %04d-%02d-%02d %02d:%02d:%02d", menuText(kTextLastSave).c_str(),
                  slot.year % 10000, slot.month % 100, slot.day % 100, slot.hour % 100, slot.minute % 100,
                  slot.second % 100);

    return text;
}
}  // namespace

void MainMenu::slotsEnter() {
    // 0x101A8580: (0x101ACAD0, the slots' developer labels: not shown) the delete button allowed
    // (+0xCE), the screen sent next time whatever it was (0x10008310), the DRC skin, parameter 0xA9
    // at 2, the popups cleared with "No" chosen, the erase's wait off, no popup row
    slotsListShown_ = true;
    slotsForce_ = true;
    menuEvent(kSlotsHudCommanderPlayer, "displaySoloMultiDRCEvent", {"1", "0"});
    if (g_AIFunctionTable) g_AIFunctionTable->SND_InstanceParamSet(0, kMusicParameter, kMusicParameterOnSlots);

    popup_ = false;
    difficultyPopup_ = false;
    popupChoice_ = true;
    finishedPopup_ = false;
    erasing_ = false;
    popupRow_ = -1;
}

void MainMenu::slotsShow(bool force) {
    // 0x10008830(selection, +0xCE) -> 0x10009D50: the save screen's 20 strings, sent when they
    // differ from the last ones (or it's forced)
    SaveManager* saveManager = saves();
    if (!saveManager) return;

    const SaveManager::SlotInfo normalSlot = saveManager->slotInfo(kNormalSlot);
    const SaveManager::SlotInfo survivalSlot = saveManager->slotInfo(kSurvivalSlot);
    const SaveManager::SlotInfo& selected = selection_ == kSurvivalSlot ? survivalSlot : normalSlot;
    std::array<std::string, kSaveScreenStrings> strings{};

    strings[kStringShown] = "1";
    strings[kStringOnlineSkin] = "0";  // 0x102DC9D0(0): the online skin
    strings[kStringSelectedRow] = std::to_string(selection_ + 1);

    // The banner under the logo: the selected slot's mode (0x10008830: rank 0xA1 + (selection != 0),
    // "In NORMAL mode, ..." / "In SURVIVAL mode, ...")
    strings[kStringBanner] = menuText(selection_ != 0 ? kTextSurvivalBanner : kTextNormalBanner);
    strings[kStringNormalMode] = std::to_string(mode(normalSlot));
    strings[kStringSurvivalMode] = std::to_string(mode(survivalSlot));
    strings[kStringNormalPlaytime] = playtime(normalSlot);
    strings[kStringNormalDate] = date(normalSlot, "");
    if (normalSlot.present) {
        // "Survivors Played n" (0xA7), "Survivor Played n" (0xA8) under two: the deaths and the one alive
        const u32 count = normalSlot.deaths + (normalSlot.dead ? 0 : 1);
        strings[kStringSurvivors] =
            menuText(count < 2 ? kTextSurvivorPlayed : kTextSurvivorsPlayed) + " " + std::to_string(count);
    }

    strings[kStringSurvivalPlaytime] = playtime(survivalSlot);
    strings[kStringSurvivalDate] = date(survivalSlot, "NOPE");

    // Slot 1's score: its record's, else the global's survivorHighScore when there's one (0x28: Best
    // Survivor Score), else "NOPE"
    const u32 score = survivalSlot.present ? survivalSlot.score : saveManager->survivorHighScore();
    strings[kStringSurvivalScore] = survivalSlot.present || i32(score) >= 1
                                        ? menuText(kTextBestSurvivorScore) + " " + std::to_string(score)
                                        : std::string("NOPE");

    strings[kStringBackStyle] = "4";
    strings[kStringBackLabel] = menuText(MenuList::kBackButtonRank);  // BACK

    // OK (style 5, rank 99) on an empty or playable slot, none otherwise
    strings[kStringOkStyle] = "5";
    strings[kStringOkLabel] = menuText(MenuList::kOkButtonRank);

    // DELETE (style 2, rank 0x19) on a saved slot while +0xCE allows it
    const bool erasable = force && selected.present;
    strings[kStringDeleteStyle] = erasable ? "2" : "10";
    strings[kStringDeleteLabel] = erasable ? menuText(kTextDelete) : std::string();

    // The captions under the slots, by their modes
    const i32 normalMode = mode(normalSlot);
    const i32 survivalMode = mode(survivalSlot);

    // (nested ?: as the DLL has it: an if chain or a helper compiled to a jump table)
    strings[kStringNormalCaption] = menuText(normalMode == kModeCompleted          ? kTextNormalCompleted
                                             : normalMode == kModeChickenOrLost    ? kTextNormalChicken
                                             : normalMode == kModeChickenCompleted ? kTextNormalChickenCompleted
                                                                                   : kTextNormalOther);
    strings[kStringSurvivalCaption] = menuText(survivalMode == kModeCompleted       ? kTextSurvivalSurvivor
                                               : survivalMode == kModeChickenOrLost ? kTextSurvivalLost
                                                                                    : kTextSurvivalOther);

    // Nothing is sent again unless a string changed (or the screen was forced)
    if (!slotsForce_ && strings == slotsSent_) return;
    slotsSent_ = strings;
    slotsForce_ = false;

    std::array<const char*, kSaveScreenStrings> argv{};
    for (size_t j = 0; j < strings.size(); ++j) argv[j] = strings[j].c_str();
    if (g_FIRe_FIRe_Interface)
        g_FIRe_FIRe_Interface->eventCall(kSlotsHudMenuPlayer, "displaySaveScreenEvent", u16(kSaveScreenStrings),
                                         argv.data());
    // (0x10006F40: the GamePad's copy, player 7's: not mirrored)
}

void MainMenu::slotChosen(i32 slot, bool newGame, bool easy) {
    // 0x101A79A0's confirm: a new game's profile (0x101BB750; Survival's 0x101BE8F0 for slot 1, the
    // Chicken choice's 0x101BE870) and the loading bank's item 10 (0xF for Chicken; 0x10191F50), or
    // the saved one's read asked (0x101BD290) and item 10; then the lists reset (0x101AFA20), the
    // music off and, after the 0.3 s transition, event 6 (the ready state) or 8 (the continue's wait)
    SaveManager* saveManager = saves();
    if (!saveManager) return;

    selectedSlot_ = slot;
    newGame_ = newGame;
    if (newGame) {
        saveManager->newGame(u32(slot));
        if (slot == kSurvivalSlot) saveManager->testSurvivalSet(true);
        if (easy) saveManager->easyModeSet(true);
    } else {
        saveManager->loadRequest(u32(slot));
    }

    if (PlayerManager* players = PlayerManager::instance())
        players->loadingSounds().playItem(easy ? kLoadingItemChicken : kLoadingItemStandard, false, nullptr, 0, false,
                                          kCueFlags);

    menuEvent(kSlotsHudMenuPlayer, "resetSoloMultiEvent", {});
    menuEvent(kSlotsHudMenuPlayer, "displaySoloMultiScrollbarEvent", {"0"});
    menuEvent(kSlotsHudCommanderPlayer, "displaySoloMultiScrollbarDRCEvent", {"0"});
    musicSet(false);
    transitionQueue(newGame ? kEventToReady : kEventToContinue, kSlotTransition, -1);
}

// MainMenu::slotsUpdate is 181 lines and stays whole: its steps (the three popups' confirms, the back, the moves, the
// toggle, the delete) all read and write the menu's private popup members, and MainMenu.h (which would have to declare
// a member function for each) is not this file's to edit; a file-local function could not reach them.
void MainMenu::slotsUpdate() {
    // 0x101A79A0
    SaveManager* saveManager = saves();
    if (!saveManager) return;

    if (!popup_ && !difficultyPopup_ && !finishedPopup_) slotsShow(slotsListShown_);

    // The input, unless a finished game is being erased
    const i32 previousSelection = selection_;
    i32 code = kMenuNone;
    if (!erasing_) {
        code = menuInputRead(&selection_, kSlotCount, &timer_, false, kAllInputDevices);
    } else if (!saveManager->slotInfo(u32(previousSelection)).present) {
        // The finished game's slot erased: its popup hidden, then on as a confirm on the empty slot
        erasing_ = false;
        menuPopupHide(true);
        popupShown_ = false;
        code = kMenuConfirm;
    }

    if (erasing_) return;

    // A popup closed: hidden, the row it was opened on selected again, the list's delete button shown
    const auto popupClose = [this] {
        menuPopupHide(true);
        selection_ = popupRow_;
        popupShown_ = false;
        popupRow_ = -1;
        slotsListShown_ = true;
    };

    switch (code) {
        case kMenuConfirm:
        case kMenuStart: {
            stateToLoad_ = kNightmare;  // 0x101AFEE0(M00_Nightmare, map 0x68, single player)
            mapToLoad_ = kNightmareMap;

            // The delete popup
            if (popup_) {
                // The delete popup: Yes erases the slot (0x101BCAD0) and waits for it (event 9)
                menuSound(kSlotsCueConfirm);
                const i32 row = popupRow_;
                popupClose();
                if (!popupChoice_) {
                    saveManager->eraseRequest(u32(row));
                    machine_.post(kEventSlotErase);
                }

                popup_ = false;
                return;
            }

            // The difficulty popup
            if (difficultyPopup_) {
                // Chicken (the first button) or Standard
                const i32 row = popupRow_;
                menuPopupHide(true);
                popupShown_ = false;
                selection_ = row;
                popupRow_ = -1;
                difficultyPopup_ = false;
                slotChosen(row, true, !popupChoice_);

                return;
            }

            // The finished game's popup
            if (finishedPopup_) {
                menuSound(kSlotsCueConfirm);
                if (popupChoice_) {
                    popupClose();
                    finishedPopup_ = false;
                    return;
                }

                // Yes: the finished game erased, then a new one on the slot
                saveManager->eraseRequest(u32(popupRow_));
                erasing_ = true;
                finishedPopup_ = false;

                return;
            }

            // No popup: the slot under the selection is chosen
            const i32 slot = selection_;
            const SaveManager::SlotInfo info = saveManager->slotInfo(u32(slot));
            if (info.present) {
                if (info.gameover) {
                    // "This game has been completed" (0x103) or "This game is over" (0x106, a dead
                    // survivor's): erase it for a new one?
                    menuSound(kSlotsCueConfirm);
                    slotsListShown_ = false;
                    popupRow_ = slot;
                    popupChoice_ = true;
                    finishedTitle_ = info.dead ? kTextGameOver : kTextGameCompleted;
                    menuPopupShow(menuText(finishedTitle_), menuText(kSlotsTextYes), menuText(kSlotsTextNo), 1, false);
                    finishedPopup_ = true;
                    popupShown_ = true;

                    return;
                }

                slotChosen(slot, false, false);
                return;
            }

            if (slot == kNormalSlot) {
                // The normal slot's difficulty: Chicken / Standard, on Standard
                menuSound(kSlotsCueConfirm);
                slotsListShown_ = false;
                popupRow_ = kNormalSlot;
                popupChoice_ = true;
                menuPopupShow(menuText(kTextStandardDescription), menuText(kTextChickenButton),
                              menuText(kTextStandardButton), 1, false);
                difficultyPopup_ = true;
                popupShown_ = true;

                return;
            }

            slotChosen(slot, true, false);
            return;
        }
        case kMenuBack:
            menuSound(kSlotsCueBack);
            if (difficultyPopup_ || popup_ || finishedPopup_) {
                popupClose();
                difficultyPopup_ = popup_ = finishedPopup_ = false;
                return;
            }

            // Back to the top menu: the outgame camera's transition 4 and cue 6
            if (OutgameManager* outgame = OutgameManager::instance())
                if (outgame->transition(kOutgameTopTransition)) menuSound(kCueOutgameCamera);
            menuEvent(kSlotsHudMenuPlayer, "resetSoloMultiEvent", {});
            menuEvent(kSlotsHudMenuPlayer, "displaySoloMultiScrollbarEvent", {"0"});
            menuEvent(kSlotsHudCommanderPlayer, "displaySoloMultiScrollbarDRCEvent", {"0"});
            transitionQueue(kEventToTop, kSlotTransition, -1);

            return;
        case kMenuDown:
        case kMenuUp:
        case kMenuStickDown:
        case kMenuStickUp:
            if (finishedPopup_ || popup_) {
                selection_ = previousSelection;
                return;
            }

            if (!difficultyPopup_) {
                menuSound(kSlotsCueMove);
                slotsListShown_ = true;
            }

            return;
        case kMenuRight:
        case kMenuLeft:
        case kMenuStickRight:
        case kMenuStickLeft:
            if (!popup_ && !difficultyPopup_ && !finishedPopup_) return;

            popupChoice_ = !popupChoice_;
            menuSound(kSlotsCueMove);
            if (popup_) {
                menuPopupShow(menuText(kTextAreYouSure), menuText(kSlotsTextYes), menuText(kSlotsTextNo),
                              popupChoice_ ? 1 : 0, false);
            } else if (difficultyPopup_) {
                // The popup's text describes the difficulty chosen: 0x122 Chicken's ("Chicken: for newbie
                // survivors."), 0xAE Standard's ("Standard: survival as it should be.")
                menuPopupShow(menuText(popupChoice_ ? kTextStandardDescription : kTextChickenDescription),
                              menuText(kTextChickenButton), menuText(kTextStandardButton), popupChoice_ ? 1 : 0, false);
            } else {
                menuPopupShow(menuText(finishedTitle_), menuText(kSlotsTextYes), menuText(kSlotsTextNo),
                              popupChoice_ ? 1 : 0, false);
            }

            popupShown_ = true;
            return;
        case kMenuDelete:
            // DELETE on a saved slot: "ARE YOU SURE?" (0x1A), on "No"
            if (saveManager->slotInfo(u32(selection_)).present && !difficultyPopup_ && !popup_) {
                menuSound(kSlotsCueConfirm);
                slotsListShown_ = false;
                popupRow_ = selection_;
                popupChoice_ = true;
                menuPopupShow(menuText(kTextAreYouSure), menuText(kSlotsTextYes), menuText(kSlotsTextNo), 1, false);
                popup_ = true;
                popupShown_ = true;
            }

            return;
        default:
            return;
    }
}

}  // namespace Rabbids
