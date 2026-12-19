#pragma once

#include <array>
#include <string>
#include <vector>

#include "Abi/Handles.h"
#include "Gear/Types.h"
#include "Rabbids/Library/StateMachine.h"

namespace Rabbids {

// GF+0xCC (0x258 bytes, constructed by 0x1019B040 -> 0x101A16C0): the PC menus. Its machine (+4,
// context +0x1C) runs the front end's pages and the in-game pause list on the shipped HUD_MENU
// movie (FIRe player 8) and its HUD_MENU_COMMANDER companion (player 7); a second machine (+0x44,
// context +0x5C, 0x101A38E0) holds the overlays (a lost pad's screen). docs/gameplay/flow/
// front_end.md. The pages are split by concept: MainMenu.cpp (the machine, the start screen, the
// top menu, the pause list, the music), MainMenuOptions.cpp (the options and their pages),
// MainMenuSlots.cpp (the save slots).
class MainMenu {
public:
    // The machine's states (0x101A16C0; each one's handlers at its stateAdd)
    enum State : i32 {
        kRoot = 4,
        kStartScreen = 5,    // 0x101AEB30 / 0x101AF180 / 0x101AE920: "Press <8> to start"
        kAttract = 6,        // 0x101A7800 / 0x101A7890 / 0x101A7690: the 30 s idle movie
        kDebug = 7,
        kDebugList = 8,
        kDebugPage = 9,  // the developer pages (0x101AB7B0...)
        kMapLauncher = 0xA,  // 0x101ACAA0 / 0x101AC930: the developer's level list
        kOptionsRoot = 0xB,  // 0x101AAA30 / 0x101AAA90: the options snapshot
        kOptions = 0xC,      // 0x101ACF10 / 0x101ACD40
        kController = 0xD,   // 0x101A8F90 / 0x101A8CD0
        kControls = 0xE,     // 0x101A94C0 / 0x101A93E0
        kKeyboardMouse = 0xF,  // 0x101AB010 / 0x101AAD60
        kRemap = 0x10,       // 0x101A8B60 / 0x101A8BA0 / 0x101A8850
        kDisplay = 0x11,     // 0x101AA1E0 / 0x101AA260 / 0x101A9BF0
        kSound = 0x12,       // 0x101AE7D0 / 0x101AE850 / 0x101AE530
        kLanguage = 0x13,    // 0x101AB4E0 / 0x101AB1D0
        kCredits = 0x14,     // 0x101A9960 / 0x101A9AA0 / 0x101A98A0
        kRewards = 0x15,     // 0x101AF670 / 0x101AF3F0: the Uplay rewards
        kProfileWait = 0x16, // 0x101AAC10 / 0x101AAC30 / 0x101AAB30
        kTop = 0x17,         // 0x101AE230 / 0x101AE2B0 / 0x101ADD70
        kSlotsRoot = 0x18,   // 0x101ACBC0 / 0x101ACC20
        kSlotsRefresh = 0x19,  // 0x101ADC20 / 0x101ADBB0
        kSlots = 0x1A,       // 0x101A8580 / 0x101A79A0
        kContinueLoad = 0x1B,  // 0x101AC6E0
        kSlotErase = 0x1C,   // 0x101AA460
        kReadyRoot = 0x1D,
        kReady = 0x1E,       // 0x101AC6C0: the game flow's players made
        kPause = 0x1F,       // 0x101ACF90 / 0x101ACFF0 / 0x101ACF40
        kMultiplayer = 0x21, // 0x101AF790
    };

    // The events the machine's transitions are keyed on (0x101A16C0's transitionAdd calls; a page posts one
    // through machine_.post or transitionQueue). [I] The names are ours: what the transition they start does.
    enum PageEvent : i32 {
        kEventForward = 6,  // the page is done: on to the next one (the start screen's press, a slot...)
        kEventBack = 7,  // the page's Back: to the page before
        kEventContinue = 8,  // the save slots: the profile's continue (state 0x1B)
        kEventErase = 9,  // the save slots: the slot's erase (state 0x1C)
        kEventOptions = 0xA,  // to the options list
        kEventDebug = 0xB,  // to the developer pages (no retail path posts it)
        kEventMapLauncher = 0xD,  // to the developer's level list
        kEventController = 0xF,  // the options list's rows: the controller page
        kEventControls = 0x10,  // the controls layout page
        kEventKeyboardMouse = 0x11,  // the keyboard and mouse page
        kEventRemap = 0x12,  // the keyboard page's remap page
        kEventDisplay = 0x13,  // the display page
        kEventSound = 0x14,  // the sound page
        kEventLanguage = 0x15,  // the language page
        kEventCredits = 0x16,  // the credits page
        kEventRewards = 0x17,  // the Uplay rewards page
        kEventPause = 0x18,  // the root's: the in-game pause list (state 0x1F)
        kEventMultiplayer = 0x1A,  // the root's: the multiplayer page (state 0x21)
        kEventAttract = 0x1D,  // the start screen's idle time is over: the attract movie
        kEventBackToStartScreen = 0x1E,  // the attract movie's end (or an input): back to the start screen
    };

    // The overlay machine's states (0x101A38E0). [I] The names are ours; 8 and 9 aren't mirrored.
    enum OverlayState : i32 {
        kOverlayRoot = 4,
        kOverlayIdle = 5,  // the first child: nothing shown
        kOverlayShown = 6,  // the parent of the screens (overlayShown() asks for it)
        kOverlayLostPad = 7,  // 0x101AA5B0: a lost pad's screen
        kOverlayScreen8 = 8,  // 0x101AA9A0
        kOverlayScreen9 = 9,  // 0x101AA790
    };

    // The menu cues (menuSound(item), 0x100099F0). [I] The names are ours: when the DLL plays them.
    enum Cue : i32 {
        kCueMove = 0,  // the selection moved, a popup's choice toggled
        kCueStart = 1,  // the start screen's press
        kCueConfirm = 2,  // a row confirmed
        kCueBack = 3,  // Back
        kCueCameraTransition = 5,  // the outgame camera's transition 0 or 3 played (the Campaign and Options rows)
    };

    // The FIRe players of the menu's movies (menuEvent's first argument; the game flow's masks hold the same bits)
    static constexpr u32 kHudCommanderPlayer = 7;  // HUD_MENU_COMMANDER, the GamePad's twin
    static constexpr u32 kHudMenuPlayer = 8;  // HUD_MENU
    static constexpr u32 kSavingPlayer = 9;  // the saving movie

    // 0x10009A60's mask: every device (the keyboard 4, the menu's controller 2, the pads 8, the mouse 1)
    static constexpr u32 kInputAllDevices = 0xFFFF;

    // A page's transition (the camera's) before its event is posted: 0x3F333333, 0.7 s
    static constexpr f32 kTransitionTime = 0.7f;

    // The menu bank's texts the popups and the on / off rows share (menuText, file 5)
    static constexpr i32 kTextYes = 0x53;  // the popup's first button, an option's "on"
    static constexpr i32 kTextNo = 0x54;  // the popup's second button, an option's "off"

    // 0x101AE920: the idle time on the start screen (the literal 30.0) before the attract movie
    static constexpr f32 kAttractIdleTime = 30.0f;

    MainMenu();  // 0x101A16C0: the fields, the two machines

    // 0x101AFF50(start): the pages' fields cleared, the FIRe players, the menu's controller, the
    // machine stopped and (`start`) started: the first time at the start screen (+0x104), later
    // past it (event 6 dispatched now); the two movies' players, the empty value strips
    void reset(bool start);

    // 0x101A6B30: the two movies' players off, the machine stopped, the transition dropped
    void close();

    // 0x101A6A40 (the death's exit, 0x1019EE40, outside multiplayer): the value strips emptied (8,
    // 7), the two movies' players marked hidden (+0x214 / +0x218's +0x38: [I] not mirrored, FIRe's
    // players are the game flow's mask), hideEverythingEvent to both movies (an empty argument), the
    // popup's flag (+0x234) cleared: the death screen leaves the HUD_MENU movie
    void hideEverything();

    // 0x101B0160: close, the music off, the menu's controller deleted (the game flow's 0xB exit,
    // and the pause's exit unless it quits to the menu)
    void sessionExit();

    // 0x101B0230: the input timer, the pending transition's countdown (then its event) or the
    // machine's tick, the users' sign-outs (0x101B0540), the two movies' visibility
    void update(f32 dt);

    // 0x101B0190: while no transition is pending (and the game manager's gate, 0x10288D00): a lost
    // pad's event 0x19 on the overlay machine, its clock and tick (every play and menu frame)
    void overlayUpdate(f32 dt);

    // 0x101A46A0: the pause's reset (0x101A4700: the saved selections cleared, the machine started
    // again, the controller) and its event 0x18 (-> state 0x1F), the value strips emptied
    void pauseReset();

    // 0x101A6C90: the overlay machine shows one (its state 6's subtree)
    bool overlayShown() const { return overlay_.active(kOverlayShown); }

    // 0x10013B30(0x1E) on the machine: a game is chosen (the game flow's 0x1019E0E0)
    bool ready() const { return machine_.currentIs(kReady); }
    bool newGame() const { return newGame_; }  // +0xEC
    bool developerList() const { return developerList_; }  // +0xB4: chosen in the map launcher
    u32 stateToLoad() const { return stateToLoad_; }  // +0xA8
    i32 mapToLoad() const { return mapToLoad_; }  // +0xAC
    i32 selectedSlot() const { return selectedSlot_; }

    // +0x255: set while the reset (0x101AFF50) runs the machine past the start screen
    bool resetting() const { return resetting_; }

    // The start screen's music (0x101AEB30): the in-session check, the "Press <8> to start" event
    // and parameter 0xA9 at 0 before the music starts
    void musicSet(bool on);  // 0x101AF840

    // The loading and saving screens (MainMenu.cpp), which the game flow's update shows
    // (0x101A0D00). 0x101A4420: the loading screen with `text`, `full` the flow's loading states'
    // (the TV's view off behind it); 0x101A48B0: the saving screen (`paused`: the flow's pause flag);
    // 0x101A6BC0: both hidden
    void loadingScreenShow(bool full, const std::string& text);
    void savingScreenShow(bool paused, const std::string& text);
    void loadingScreensHide();

    // The input's view of the menu (0x10009A60 and its readers)
    bool cursorShown() const { return cursorShown_; }  // +0xCC (0x101A6CE0)
    void cursorShownSet(bool on) { cursorShown_ = on; }  // 0x101AFED0
    i32 scrollStart() const { return scroll_; }  // +0x244
    bool popupChoice() const { return popupChoice_; }  // +0x226
    void popupChoiceSet(bool second) { popupChoice_ = second; }

    void creditsMusicSet(bool on);  // 0x101AB600, also called by GameFlow credits

private:
    // MainMenu.cpp
    void startScreenEnter();  // 0x101AEB30
    void startScreenExit();  // 0x101AF180
    void startScreenUpdate();  // 0x101AE920
    void startPressed();  // 0x101AF1F0
    OBJ* attractObject() const;  // the universe's m_LoadingCine (the attract movie's cinematic)
    void attractEnter();  // 0x101A7800
    void attractExit();  // 0x101A7890
    void attractUpdate();  // 0x101A7690
    void profileWaitEnter();  // 0x101AAC10
    void profileWaitExit();  // 0x101AAC30
    void profileWaitUpdate();  // 0x101AAB30

    // MainMenu.cpp: the developer's level list (state 0xA)
    void mapLauncherEnter();  // 0x101ACAA0
    void mapLauncherShow();  // 0x101AC7D0
    void mapLauncherUpdate();  // 0x101AC930
    void topEnter();  // 0x101AE230
    void topExit();  // 0x101AE2B0
    void topShow();  // 0x101ADC40
    void topUpdate();  // 0x101ADD70
    void quitPopupShow();  // 0x101ADD70's popup (+0x22D)
    void pauseEnter();  // 0x101ACF90
    void pauseExit();  // 0x101ACFF0
    void pauseShow();  // 0x101B03E0
    void pauseUpdate();  // 0x101AD0E0
    void pausePopupShow();  // 0x101AD0E0's popup (+0x224)
    void resume();  // 0x101AD5F0: the game flow's event 0x13
    void readyEnter();  // 0x101AC6C0
    void continueLoadUpdate();  // 0x101AC6E0
    void slotEraseUpdate();  // 0x101AA460
    void slotsRootEnter();  // 0x101ACBC0
    void slotsRefreshEnter();  // 0x101ADC20
    void slotsRefreshUpdate();  // 0x101ADBB0

    // A page's transition (0x101ADD70 and the pages): the event queued at +0x21C with +0x220's
    // seconds before it's posted, the transition frame (0x101AFAD0) shown with `selection`
    void transitionQueue(i32 event, f32 seconds, i32 selection);

    // MainMenuOptions.cpp
    void optionsRootEnter();  // 0x101AAA30
    void optionsEnter();  // 0x101ACF10
    void optionsShow();  // 0x101ACC50
    void optionsUpdate();  // 0x101ACD40

    // The pages' entries (0x101A8F90, 0x101AB010, 0x101AA1E0, 0x101AE7D0, 0x101AB4E0, 0x101AF670):
    // the selection, the timer, the options snapshot (0x1A dwords of universe +0x10D0)
    void pageReset();
    void optionsSave();  // 0x101AAAB0: the global saved when the options changed (0x1018E1A0)
    void pageBack();  // a page's Back: cue 3, the save, the empty strip, event 7
    void pageResume();  // pad Start in session: the save, cue 2, resume (0x101AD5F0)
    bool scrollBy(i32 step);  // 0x101AFA80
    void optionsReset(i32 category);  // 0x1018E490
    void controllerEnter();  // 0x101A8F90
    void controllerShow();  // 0x101A8BC0
    void controllerValueShow();  // 0x101A9030
    void controllerUpdate();  // 0x101A8CD0
    void controlsEnter();  // 0x101A94C0 -> 0x101A9140
    void controlsExit();  // 0x101A9010
    void controlsUpdate();  // 0x101A93E0
    void keyboardMouseEnter();  // 0x101AB010
    void keyboardMouseShow();  // 0x101AAC80
    void keyboardMouseValueShow();  // 0x101AB090
    void keyboardMouseUpdate();  // 0x101AAD60
    void remapEnter();  // 0x101A8B60
    void remapExit();  // 0x101A8BA0
    void remapShow();  // 0x101A8600
    void remapUpdate();  // 0x101A8850
    void displayEnter();  // 0x101AA1E0
    void displayExit();  // 0x101AA260
    void displayShow();  // 0x101A9B00
    void displayValueShow();  // 0x101AA2A0
    void displayUpdate();  // 0x101A9BF0
    void soundEnter();  // 0x101AE7D0
    void soundExit();  // 0x101AE850
    void soundShow();  // 0x101AE4B0
    void soundValueShow();  // 0x101AE880
    void soundUpdate();  // 0x101AE530
    void languageEnter();  // 0x101AB4E0
    void languageShow();  // 0x101AB140
    void languageValueShow();  // 0x101AB5A0
    void languageUpdate();  // 0x101AB1D0
    void creditsEnter();  // 0x101A9960
    void creditsExit();  // 0x101A9AA0
    void creditsUpdate();  // 0x101A98A0

    void rewardsEnter();  // 0x101AF670
    void rewardsShow();  // 0x101AF340
    void rewardsUpdate();  // 0x101AF3F0

    // MainMenuSlots.cpp
    void slotsEnter();  // 0x101A8580
    void slotsShow(bool force);  // 0x10008830 -> 0x10009D50 (sent when it differs)
    void slotsUpdate();  // 0x101A79A0
    void slotChosen(i32 slot, bool newGame, bool easy);  // 0x101A79A0's confirm paths

    // MainMenuCoop.cpp (ours, docs/after-finishing/coop.md 12.25): the CO-OP CAMPAIGN pages in the multiplayer state (0x21,
    // which the PC DLL leaves empty): host or join through the host's lobby (CoopLink::lobby), the name, the lobby, START
    enum class CoopPage : u8 {
        Root,  // HOST A GAME, JOIN A GAME, SETTINGS
        HostChoice,  // the host's saved game or a new one
        Name,  // the name being typed
        Address,  // the host's address being typed
        Lobby,  // who is in; the host's START, COPY ADDRESS; LEAVE
        Message,  // why a session ended or could not start
        JoinChoice,  // JOIN BY ADDRESS, or FIND GAMES ON THIS NETWORK
        LocalNetwork,  // the local network's games (coop.md 12.30), searched for while shown
        Settings,
        Appearance,
        Professions,
    };
    void coopProfessionsLoad();
    std::vector<std::string> coopJobs_;
    void coopEnter();
    void coopExit();
    void coopUpdate();
    void coopShow();
    void coopPageSet(CoopPage page);
    void coopMessage(const std::string& text);
    void coopLoad(bool host, bool newGame, bool easy);

    StateMachine machine_;  // +0x04 (context +0x1C)
    StateMachine overlay_;  // +0x44 (context +0x5C)
    f32 timer_ = 0;  // +0x84: the input's timer (0x10009A60)
    f32 overlayClock_ = 0;  // +0x88
    i32 selection_ = 0;  // +0x8C
    i32 optionsSelection_ = 0;  // +0x90: the options list's, kept while a page is open
    i32 pauseSelection_ = 0;  // +0x94: the pause list's
    i32 topSelection_ = 0;  // +0x98: the top menu's
    bool startScreenShown_ = false;  // +0x9C: 0x101AEB30's first-time checks done
    i64 musicInstance_ = -1;  // +0xA4: SND_Mus_StartScreen's instance (0x101AF840)
    u32 stateToLoad_ = 0;  // +0xA8: the state the chosen game loads
    i32 mapToLoad_ = 0;  // +0xAC
    u32 launcherStart_ = 0;  // +0xA0: the map launcher's first row shown
    bool developerList_ = false;  // +0xB4: the game was chosen in the map launcher
    bool cursorShown_ = false;  // +0xCC
    bool topEntered_ = false;  // +0xCD
    bool slotsListShown_ = false;  // +0xCE: the slots' delete button may show
    bool newGame_ = false;  // +0xEC
    bool firstReset_ = true;  // +0x104: the first reset stops at the start screen
    i32 transitionEvent_ = -1;  // +0x21C
    f32 transitionTime_ = 0;  // +0x220
    bool popup_ = false;  // +0x224: a page's popup (the pause's quit, the display notice...)
    bool difficultyPopup_ = false;  // +0x225: the normal slot's Chicken / Standard choice
    bool popupChoice_ = false;  // +0x226: the popup's second button selected
    bool finishedPopup_ = false;  // +0x227: a finished or lost game's "start a new one?"
    i32 finishedTitle_ = 0;  // +0x228
    bool erasing_ = false;  // +0x22C: waiting for the slot's erase before a new game
    bool quitPopup_ = false;  // +0x22D: the top menu's exit popup
    i32 popupRow_ = -1;  // +0x230: the row the popup was opened on
    bool popupShown_ = false;  // +0x234
    f32 idle_ = 0;  // +0x238: the start screen's idle time
    f32 dt_ = 0;  // +0x23C: the update's dt
    bool attract_ = false;  // +0x240: the attract movie runs
    i32 scroll_ = 0;  // +0x244: the long lists' first row shown
    bool pauseRedisplay_ = false;  // +0x24C: the pause list to send again
    bool resetting_ = false;  // +0x255
    bool profileTextShown_ = false;  // +0x256
    i32 remapAwait_ = -1;  // DAT_103586F4: the remap row waiting for a key
    i32 selectedSlot_ = 0;

    // 0x10009D50's last save-screen arguments (DAT_1035C248...) and its force flag (DAT_103562A8)
    std::array<std::string, 20> slotsSent_{};
    bool slotsForce_ = true;
    std::vector<i32> optionsSnapshot_;  // +0 (0x101AAA30): the options as 0x1018E1A0 compares them

    // The co-op pages (ours, MainMenuCoop.cpp): the page, the list last sent, the address last typed, the message shown
    CoopPage coopPage_ = CoopPage::Root;
    CoopPage coopDestination_ = CoopPage::Root;
    f32 coopTransition_ = 0;
    i32 coopJobStart_ = 0;
    std::string coopShown_;
    std::string coopAddress_;
    std::string coopMessageText_;
    bool coopWoman_ = false;
    i32 coopProfession_ = -1;
    bool coopHostNewGame_ = true;  // the host's choice: a new game (else its saved one)

    // The credits' end (+0xE1, +0xE4, +0xE8)
    bool creditsEnding_ = false;
    f32 creditsTime_ = 0;
    i32 creditsFinished_ = 0;
};

}  // namespace Rabbids
