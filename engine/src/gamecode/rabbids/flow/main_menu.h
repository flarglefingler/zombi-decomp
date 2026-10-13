#pragma once

#include <string>
#include <vector>

#include "core/types.h"

namespace rabbids {

// GF+0xCC, constructed by 0x1019B040 -> 0x101A16C0. The retail menu has
// its own state machine; the screen is HUD_MENU (FIRe player 8), with the
// companion HUD_MENU_COMMANDER on player 7.
class MainMenu {
public:
    enum State : i32 {
        kOptions = 0xA, kController = 0xF, kControls = 0x10,
        kKeyboardMouse = 0x11, kDisplay = 0x13, kSound = 0x14,
        kRemap = 0x12,
        kLanguage = 0x15, kCredits = 0x16, kTop = 0x17,
        kSlots = 0x1A, kReady = 0x1E, kPause = 0x1F
    };

    void enter();
    void exit();
    void startScreenMusic();
    void update(f32 dt);
    void pauseEnter();
    void pauseExit();
    i32 pauseCommandTake();
    bool ready() const { return state_ == kReady; }
    bool newGame() const { return newGame_; }
    u32 stateToLoad() const { return stateToLoad_; }
    i32 selectedSlot() const { return selectedSlot_; }

private:
    struct Entry {
        i32 rank = 0, action = 0, descriptionRank = 0;
        std::string label, description;
    };
    std::string label(i32 rank) const;
    void listSet(const std::vector<Entry>& entries, i32 selected);
    void topShow();
    void pauseShow();
    void pauseUpdate(i32 code);
    void slotsShow();
    void optionsShow();
    void optionsPageShow();
    void controlsShow();
    void creditsShow();
    void remapShow();
    void remapUpdate(i32 code);
    void optionsValueShow();
    void optionsAdjust(i32 code);
    void optionsReset();
    void topUpdate(i32 code);
    void slotsUpdate(i32 code);
    void optionsUpdate(i32 code);
    void optionsPageUpdate(i32 code);
    i32 inputCode(f32 dt);
    i32 mouseCode();
    void select(i32 slot, bool newGame);
    void musicSet(bool on);  // 0x101AF840
    void transitionQueue(State target, i32 selection, i32 cameraTransition);
    void transitionFinish();

    State state_ = kTop;
    std::vector<Entry> entries_;
    i32 index_ = 0, windowStart_ = 0, selectedSlot_ = 0;
    bool popup_ = false;
    i32 popupIndex_ = 0;
    u32 stateToLoad_ = 0;
    bool newGame_ = false;
    f32 inputTime_ = 0;
    f32 repeatTime_ = 0;
    i32 heldDirection_ = 0;
    i32 remapAwait_ = -1;
    i64 musicInstance_ = -1;  // GF+0xA4
    State transitionTarget_ = kTop;
    f32 transitionRemaining_ = 0;
    bool transitioning_ = false;
    bool pauseContext_ = false;
    i32 pauseCommand_ = 0; // 0 none, 1 resume, 2 return to title
    i32 displayWidthBefore_ = 0, displayHeightBefore_ = 0;
    bool displayFullscreenBefore_ = false, displayVsyncBefore_ = false;
};

}  // namespace rabbids
