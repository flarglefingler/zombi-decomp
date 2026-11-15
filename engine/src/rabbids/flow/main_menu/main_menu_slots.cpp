// rabbids' PC menus: the save slots (menu state 0x1A): slot 0 the normal game, slot 1 Survival.

#include <cstdio>

#include "rabbids/flow/main_menu/main_menu.h"

#include "rabbids/flow/main_menu/menu_input.h"
#include "rabbids/flow/main_menu/menu_list.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/outgame_manager.h"
#include "rabbids/player/player_manager.h"

namespace rabbids {

namespace {
constexpr f32 kSlotTransition = 0.3f;  // 0x3E99999A
constexpr u32 kNightmare = 0xADD199BF;  // M00_Nightmare

SaveManager* saves() {
    Universe* u = Universe::instance();
    return u ? &u->saves() : nullptr;
}

// 0x10009480: the slot's mode for the movie: 1 empty, 2 a game in progress, 4 one in Chicken
// (easyMode, +6) or a lost Survival game, 3 a completed game or a Survival survivor's, 5 a completed
// Chicken game ([I] the packages' check 0x10007150, ai::EngineInterface vt+0x80 for each, taken as
// installed)
i32 mode(const SaveManager::SlotInfo& s) {
    if (!s.present) return 1;
    if (!s.gameover) return s.easyMode ? 4 : 2;
    if (s.survivorMode) return s.dead ? 3 : 4;
    return s.easyMode ? 5 : 3;
}

std::string playtime(const SaveManager::SlotInfo& s) {
    // 0x10009520(slot, 1): "Playtime hh:mm:ss", "Empty" (0x14) without a record (0x11F when corrupt)
    if (!s.present) return zd_MenuText(0x14);
    const i32 t = i32(s.playTime);
    char buf[160];
    std::snprintf(buf, sizeof(buf), "%s %02d:%02d:%02d", zd_MenuText(0x25).c_str(), t / 3600, (t / 60) % 60, t % 60);

    return buf;
}

std::string date(const SaveManager::SlotInfo& s, const char* none) {
    // 0x10009520(slot, 2): "Last Save yyyy-mm-dd hh:mm:ss"; slot 0 empty "", slot 1 "NOPE"
    if (!s.present) return none;
    char buf[160];
    std::snprintf(buf, sizeof(buf), "%s %04d-%02d-%02d %02d:%02d:%02d", zd_MenuText(0x12).c_str(), s.year % 10000,
                  s.month % 100, s.day % 100, s.hour % 100, s.minute % 100, s.second % 100);

    return buf;
}
}  // namespace

void MainMenu::slotsEnter() {
    // 0x101A8580: (0x101ACAD0, the slots' developer labels: not shown) the delete button allowed
    // (+0xCE), the screen sent next time whatever it was (0x10008310), the DRC skin, parameter 0xA9
    // at 2, the popups cleared with "No" chosen, the erase's wait off, no popup row
    slotsListShown_ = true;
    slotsForce_ = true;
    zd_MenuEvent(7, "displaySoloMultiDRCEvent", {"1", "0"});
    if (g_AIFunctionTable) g_AIFunctionTable->SND_InstanceParamSet(0, 0xA9, 2.0f);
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
    SaveManager* s = saves();
    if (!s) return;
    const SaveManager::SlotInfo s0 = s->slotInfo(0), s1 = s->slotInfo(1);
    const SaveManager::SlotInfo& selected = selection_ == 1 ? s1 : s0;
    std::array<std::string, 20> a{};

    a[0] = "1";
    a[1] = "0";                                      // 0x102DC9D0(0): the online skin
    a[2] = std::to_string(selection_ + 1);

    // The banner under the logo: the selected slot's mode (0x10008830: rank 0xA1 + (selection != 0),
    // "In NORMAL mode, ..." / "In SURVIVAL mode, ...")
    a[3] = zd_MenuText(selection_ != 0 ? 0xA2 : 0xA1);
    a[4] = std::to_string(mode(s0));
    a[5] = std::to_string(mode(s1));
    a[6] = playtime(s0);
    a[7] = date(s0, "");
    if (s0.present) {
        // "Survivors Played n" (0xA7), "Survivor Played n" (0xA8) under two: the deaths and the one alive
        const u32 count = s0.deaths + (s0.dead ? 0 : 1);
        a[8] = zd_MenuText(count < 2 ? 0xA8 : 0xA7) + " " + std::to_string(count);
    }

    a[9] = playtime(s1);
    a[10] = date(s1, "NOPE");

    // Slot 1's score: its record's, else the global's survivorHighScore when there's one (0x28: Best
    // Survivor Score), else "NOPE"
    const u32 score = s1.present ? s1.score : s->survivorHighScore();
    a[11] = s1.present || i32(score) >= 1 ? zd_MenuText(0x28) + " " + std::to_string(score) : std::string("NOPE");
    a[12] = "4";
    a[13] = zd_MenuText(0x52);  // BACK

    // OK (style 5, rank 99) on an empty or playable slot, none otherwise
    a[14] = "5";
    a[15] = zd_MenuText(99);

    // DELETE (style 2, rank 0x19) on a saved slot while +0xCE allows it
    const bool erasable = force && selected.present;
    a[16] = erasable ? "2" : "10";
    a[17] = erasable ? zd_MenuText(0x19) : std::string();
    const i32 m0 = mode(s0), m1 = mode(s1);
    a[18] = zd_MenuText(m0 == 3 ? 0xA3 : m0 == 4 ? 0xAF : m0 == 5 ? 0xB0 : 0xF);
    a[19] = zd_MenuText(m1 == 3 ? 0xA5 : m1 == 4 ? 0xA4 : 0x10);
    if (!slotsForce_ && a == slotsSent_) return;
    slotsSent_ = a;
    slotsForce_ = false;
    std::array<const char*, 20> argv{};
    for (size_t j = 0; j < a.size(); ++j) argv[j] = a[j].c_str();
    if (g_FIRe_FIRe_Interface) g_FIRe_FIRe_Interface->zd_EventCall(8, "displaySaveScreenEvent", 20, argv.data());
    // (0x10006F40: the GamePad's copy, player 7's: not mirrored)
}

void MainMenu::slotChosen(i32 slot, bool newGame, bool easy) {
    // 0x101A79A0's confirm: a new game's profile (0x101BB750; Survival's 0x101BE8F0 for slot 1, the
    // Chicken choice's 0x101BE870) and the loading bank's item 10 (0xF for Chicken; 0x10191F50), or
    // the saved one's read asked (0x101BD290) and item 10; then the lists reset (0x101AFA20), the
    // music off and, after the 0.3 s transition, event 6 (the ready state) or 8 (the continue's wait)
    SaveManager* s = saves();
    if (!s) return;
    selectedSlot_ = slot;
    newGame_ = newGame;
    if (newGame) {
        s->newGame(u32(slot));
        if (slot == 1) s->zd_TestSurvivalSet(true);
        if (easy) s->easyModeSet(true);
    } else {
        s->loadRequest(u32(slot));
    }

    if (PlayerManager* players = PlayerManager::instance())
        players->loadingSounds().playItem(easy ? 0xF : 10, false, nullptr, 0, false, i64(0xFFFFFFFFu));
    zd_MenuEvent(8, "resetSoloMultiEvent", {});
    zd_MenuEvent(8, "displaySoloMultiScrollbarEvent", {"0"});
    zd_MenuEvent(7, "displaySoloMultiScrollbarDRCEvent", {"0"});
    musicSet(false);
    transitionQueue(newGame ? 6 : 8, kSlotTransition, -1);
}

void MainMenu::slotsUpdate() {
    // 0x101A79A0
    SaveManager* s = saves();
    if (!s) return;
    if (!popup_ && !difficultyPopup_ && !finishedPopup_) slotsShow(slotsListShown_);
    const i32 before = selection_;
    i32 code = kMenuNone;
    if (!erasing_) {
        code = zd_MenuInputRead(&selection_, 2, &timer_, false, 0xFFFF);
    } else if (!s->slotInfo(u32(before)).present) {
        // The finished game's slot erased: its popup hidden, then on as a confirm on the empty slot
        erasing_ = false;
        zd_MenuPopupHide(true);
        popupShown_ = false;
        code = kMenuConfirm;
    }

    if (erasing_) return;
    const auto popupClose = [this] {
        zd_MenuPopupHide(true);
        selection_ = popupRow_;
        popupShown_ = false;
        popupRow_ = -1;
        slotsListShown_ = true;
    };

    switch (code) {
        case kMenuConfirm:
        case kMenuStart: {
            stateToLoad_ = kNightmare;  // 0x101AFEE0(M00_Nightmare, map 0x68, single player)
            mapToLoad_ = 0x68;
            if (popup_) {
                // The delete popup: Yes erases the slot (0x101BCAD0) and waits for it (event 9)
                zd_MenuSound(2);
                const i32 row = popupRow_;
                popupClose();
                if (!popupChoice_) {
                    s->eraseRequest(u32(row));
                    machine_.post(9);
                }

                popup_ = false;
                return;
            }

            if (difficultyPopup_) {
                // Chicken (the first button) or Standard
                const i32 row = popupRow_;
                zd_MenuPopupHide(true);
                popupShown_ = false;
                selection_ = row;
                popupRow_ = -1;
                difficultyPopup_ = false;
                slotChosen(row, true, !popupChoice_);

                return;
            }

            if (finishedPopup_) {
                zd_MenuSound(2);
                if (popupChoice_) {
                    popupClose();
                    finishedPopup_ = false;
                    return;
                }

                // Yes: the finished game erased, then a new one on the slot
                s->eraseRequest(u32(popupRow_));
                erasing_ = true;
                finishedPopup_ = false;

                return;
            }

            const i32 slot = selection_;
            const SaveManager::SlotInfo info = s->slotInfo(u32(slot));
            if (info.present) {
                if (info.gameover) {
                    // "This game has been completed" (0x103) or "This game is over" (0x106, a dead
                    // survivor's): erase it for a new one?
                    zd_MenuSound(2);
                    slotsListShown_ = false;
                    popupRow_ = slot;
                    popupChoice_ = true;
                    finishedTitle_ = info.dead ? 0x106 : 0x103;
                    zd_MenuPopupShow(zd_MenuText(finishedTitle_), zd_MenuText(0x53), zd_MenuText(0x54), 1, false);
                    finishedPopup_ = true;
                    popupShown_ = true;

                    return;
                }

                slotChosen(slot, false, false);
                return;
            }

            if (slot == 0) {
                // The normal slot's difficulty: Chicken / Standard, on Standard
                zd_MenuSound(2);
                slotsListShown_ = false;
                popupRow_ = 0;
                popupChoice_ = true;
                zd_MenuPopupShow(zd_MenuText(0xAE), zd_MenuText(0xAB), zd_MenuText(0xAC), 1, false);
                difficultyPopup_ = true;
                popupShown_ = true;

                return;
            }

            slotChosen(slot, true, false);
            return;
        }
        case kMenuBack:
            zd_MenuSound(3);
            if (difficultyPopup_ || popup_ || finishedPopup_) {
                popupClose();
                difficultyPopup_ = popup_ = finishedPopup_ = false;
                return;
            }

            // Back to the top menu: the outgame camera's transition 4 and cue 6
            if (OutgameManager* out = OutgameManager::instance())
                if (out->transition(4)) zd_MenuSound(6);
            zd_MenuEvent(8, "resetSoloMultiEvent", {});
            zd_MenuEvent(8, "displaySoloMultiScrollbarEvent", {"0"});
            zd_MenuEvent(7, "displaySoloMultiScrollbarDRCEvent", {"0"});
            transitionQueue(7, kSlotTransition, -1);

            return;
        case kMenuDown:
        case kMenuUp:
        case kMenuStickDown:
        case kMenuStickUp:
            if (finishedPopup_ || popup_) {
                selection_ = before;
                return;
            }

            if (!difficultyPopup_) {
                zd_MenuSound(0);
                slotsListShown_ = true;
            }

            return;
        case kMenuRight:
        case kMenuLeft:
        case kMenuStickRight:
        case kMenuStickLeft:
            if (!popup_ && !difficultyPopup_ && !finishedPopup_) return;
            popupChoice_ = !popupChoice_;
            zd_MenuSound(0);
            if (popup_) {
                zd_MenuPopupShow(zd_MenuText(0x1A), zd_MenuText(0x53), zd_MenuText(0x54), popupChoice_ ? 1 : 0, false);
            } else if (difficultyPopup_) {
                // The popup's text describes the difficulty chosen: 0x122 Chicken's ("Chicken: for newbie
                // survivors."), 0xAE Standard's ("Standard: survival as it should be.")
                zd_MenuPopupShow(zd_MenuText(popupChoice_ ? 0xAE : 0x122), zd_MenuText(0xAB), zd_MenuText(0xAC),
                                 popupChoice_ ? 1 : 0, false);
            } else {
                zd_MenuPopupShow(zd_MenuText(finishedTitle_), zd_MenuText(0x53), zd_MenuText(0x54),
                                 popupChoice_ ? 1 : 0, false);
            }

            popupShown_ = true;
            return;
        case kMenuDelete:
            // DELETE on a saved slot: "ARE YOU SURE?" (0x1A), on "No"
            if (s->slotInfo(u32(selection_)).present && !difficultyPopup_ && !popup_) {
                zd_MenuSound(2);
                slotsListShown_ = false;
                popupRow_ = selection_;
                popupChoice_ = true;
                zd_MenuPopupShow(zd_MenuText(0x1A), zd_MenuText(0x53), zd_MenuText(0x54), 1, false);
                popup_ = true;
                popupShown_ = true;
            }

            return;
        default:
            return;
    }
}

}  // namespace rabbids
