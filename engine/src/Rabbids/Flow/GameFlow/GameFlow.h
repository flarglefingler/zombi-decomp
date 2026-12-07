#pragma once

#include <string>

#include "Abi/Handles.h"
#include "Gear/Types.h"
#include "Rabbids/Library/StateMachine.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Triggers/Trigger.h"
#include "Rabbids/UserInterface/Menus/MainMenu/MainMenu.h"

// The game flow (the universe's +0x10CC, rabbids::Universe; 0x128 bytes made by 0x1019B040, no RTTI
// or reflection: the name is ours): the gamecode's hierarchical state machine of the game's states, from the
// boot screens to the credits (docs/gameplay/flow/campaign.md 2). The universe runs its update
// first every frame (0x1018F770 -> 0x101A0D00).
//
// Mirrored: the machine's 28 states and 36 transitions as the constructor builds them, the handlers
// of a single-player session's direct start: 0xC (a session's set-up), 0xD / 0xF (loading without
// the cinematic), 0x10 (the set-up: the rebirth rule, the players' actors, the HUD), 0x11 (the direct
// start), 0x12 / 0x13 / 0x14 (in session, the start at the level manager's player spawn, play), and
// an area change's: the level change (event 9 from play) and the loading under the cinematic 0xE
// with its "press to continue". [I] The others' handlers (the front end 5-0xB and 0x1E, the pause and
// in-game menus 0x15-0x19, the end of a life 0x1A-0x1D) aren't mirrored: their states do nothing
// (docs/deviations.md). Fields are named by their offsets in GF.
namespace Rabbids {

class ActivatorEvent;

class GameFlow {
public:
    // The states (campaign.md 2)
    enum State : i32 {
        kRoot = 4,
        kOutgame = 5,
        kBootScreens = 6,
        kLogos = 7,
        kOutgameLoad = 8,
        kUserWait = 9,
        kStartScreen = 0xA,
        kMainMenu = 0xB,
        kSessionSetUp = 0xC,
        kLoading = 0xD,
        kLoadingCine = 0xE,
        kLoadingEnd = 0xF,
        kSetUp = 0x10,
        kDirectStart = 0x11,
        kInSession = 0x12,
        kStart = 0x13,
        kPlay = 0x14,
        kPause = 0x15,
        kBackpackPause = 0x16,
        kInGameMenu = 0x17,
        kState18 = 0x18,
        kOverlay = 0x19,
        kLifeEnd = 0x1A,
        kDeathScreen = 0x1B,
        kCredits = 0x1C,
        kRoundEnd = 0x1D,
        kFrontEndLoad = 0x1E,
        kStepOut = 0x1F
    };

    // GF+0x84's bits read here. 0x10 is the pause (or in-game menu) bit; 0x200 is set while a
    // script's cinematic camera holds a screen (Exec_StartCinematicCamera 0x10022B80) and cleared by
    // its stop (0x10022E90); Exec_Dialog_Play (0x1017A800) and Test_IsDialogFinished (0x10030CC0)
    // hold dialogues while it is set during missions 0x12 / 0x13 (DialogManager::flowHoldsDialogues).
    static constexpr u32 kFlagOutgame = 0x2, kFlagSessionSetUp = 0x4, kFlagPaused = 0x10, kFlagInPlay = 0x20,
                         kFlagMultiplayer = 0x40, kFlagLoading = 0x100, kFlagCinematicCamera = 0x200;

    // More bits of GF+0x84. 0x8 is set by the end of a life's state (0x1019E860, kLifeEnd's enter); 0x400
    // holds the logos state (0x1019D290); 0x2000 is set by the death screen's enter unless +0xD8
    // (0x1019EB40) and 0x4000 once the death recap has been shown (0x1019E870). [I] The names are ours.
    static constexpr u32 kFlagLifeEnd = 0x8, kFlagLogosHold = 0x400, kFlagDeathScreenSet = 0x2000,
                         kFlagDeathRecapShown = 0x4000;

    // The machine's events: the numbers the transitions of 0x1019B040 are keyed on (2 is the machine's own
    // tick, StateMachine::kTick). [I] The names are ours (what the transition they start does).
    enum Event : i32 {
        kEventBootDone = 6,            // the logos are over: on to the outgame's load
        kEventOutgameLoaded = 7,       // the outgame's state is loaded (also the front-end load's end)
        kEventLevelChange = 9,         // another level state asked for (levelChange): the loading
        kEventLoaded = 0xA,            // the loading is over: the set-up
        kEventSetUpDone = 0xB,         // the set-up is over: the start
        kEventStartDone = 0xC,         // the start is over: play
        kEventPause = 0xD,             // the pause
        kEventBackpackPause = 0xE,     // the developer pause (state 0x16, debugMenuOpen)
        kEventInGameMenu = 0xF,        // the in-game menu
        kEventInGameMenuClose = 0x10,  // the in-game menu back to play
        kEventState18 = 0x11,          // state 0x18
        kEventOverlay = 0x12,          // the overlay
        kEventResume = 0x13,           // back to play
        kEventQuitToMenu = 0x14,       // to the front end's load (quitToMenu)
        kEventDeath = 0x15,            // the end of a life: the death screen
        kEventDirectStart = 0x16,      // a session started by itself: the direct start
        kEventStepOut = 0x17,          // out of the direct start (state 0x1F)
        kEventOutgameReload = 0x18,    // back to the outgame's load
        kEventNext = 0x19,             // the state is done, on to the next screen
        kEventRoundEnd = 0x1A,         // the round's end
        kEventCredits = 0x1B,          // the credits (launchCredits)
        kEventOverlayClose = 0x1C      // the overlay back to the main menu
    };

    // The rebirth rule's bits (+0xE0, docs/gameplay/flow/death.md 2). [I] The names are ours.
    static constexpr u32 kRuleRebirth = 0x1;           // the rebirth state and loading (else the profile is over)
    static constexpr u32 kRuleSafeHouseShelter = 0x2;  // the macro map's shelter is the Safe House
    static constexpr u32 kRuleSaveRequest = 0x4;       // a save request (0x101BE7D0)
    static constexpr u32 kRuleZombieRecord = 0x8;      // the player zombie's record (0x101BFE90)
    static constexpr u32 kRuleZombieClear = 0x10;      // instead of the record, the earlier one is cleared
    static constexpr u32 kRuleLostItemsBag = 0x20;     // the mission items lost are kept as a bag
    static constexpr u32 kRuleDeathScreen = 0x40;      // the death screen's recap and confirm
    static constexpr u32 kRuleDefaultProfile = 0x80;   // the rebirth takes the default profile's player state
    static constexpr u32 kRuleDefault = 0x6F;          // the constructor's rule (0x1019B040), the whole campaign's

    // The pads' just-pressed masks and the keyboard table's slots that the flow reads (0x101A13A0, 0x100015C0).
    // [I] The names are ours.
    static constexpr i32 kPadCount = 4;             // the pads the flow scans (the four XInput pads)
    static constexpr u32 kPadMaskConfirm = 1;       // confirms the death screen
    static constexpr u32 kPadMaskSkip = 2;          // ends the loading screen
    static constexpr u32 kPadMaskStart = 0x200;     // the developer pause's Start
    static constexpr i32 kSlotKeyEscape = 0;        // the keyboard table's slot 0
    static constexpr i32 kSlotKeyEnter = 0x65;      // slot 0x65
    static constexpr i32 kSlotKeyAlternate = 0x63;  // slot 0x63

    // 0x1019B040: the fields, the machine (its states and transitions), the main menu ([I] not
    // mirrored: GF+0xCC stays null)
    GameFlow();

    // 0x101A0870 (the universe's init): the flags cleared, the state to load (+0xB0) and the map
    // (+0xA8) cleared, the machine reset and started (0x100143D0: the root and its first children,
    // 4 -> 5 -> 6 -> 7)
    void init();

    // 0x101A0D00 (the universe's update): the flow's clock (+0x94), the machine's tick (0x10014800),
    // [I] then the loading and saving texts on the main menu's movie and the online overlay's
    // check (0x101A10E0), not mirrored (the main menu, UbiServices)
    void update(f32 dt);

    // 0x1019CAC0, from the universe's 0x1018F7E0 (the AI manager's reset, rabbids::AIManager vt+0x10):
    // a world loaded without the flow asking (+0x84 bit 8 clear) starts a session by itself: the
    // loading manager takes the loaded state (0x101B1E50), +0xD8 = !+0xD9 (+0xD9 cleared), event 0x17
    // when the direct start (0x11) is the current state, then 0x16 (both dispatched now)
    void directStartCheck();

    // 0x101A0C00: a level change (Rabbids/Flow/GameFlow/GameFlow.cpp): the load's mode (+0xDC), +0xD8 and
    // +0xD9 cleared, the state to load (+0xB0) and the map (+0xA8), then event 9 posted (or, without
    // `post`, dispatched now). rabbids::SynchroLoading's (modes 5, 6), the GamePad map's travel (3),
    // Exec_ReloadWorldBeforeDying's (4)
    void levelChange(u32 state, i32 mapId, i32 mode, bool postIt);

    // +0x14: a life has ended (the death's bookkeeping, 0x101A03E0)
    bool lifeEnded() const { return lifeEnded_; }

    // 0x101A1490: the loading text's flag (+0x19; +0x1F set when it changes), which a door waiting for
    // its room's load sets (0x10155500, 0x101555D0); the update shows it (displayUpdate)
    void loadingTextSet(bool on) {
        displayDirty_ = displayDirty_ || display19_ != on;
        display19_ = on;
    }

    bool loadingText() const { return display19_; }

    // Its PlayerInterface vt+0x3C call is empty on PC (EXE 0xD0F818 -> 0x627F00).
    void savingTextSet(bool on) {  // 0x101A14B0
        if (display1A_ == on) return;
        display1A_ = on;
        displayDirty_ = true;
        if (on && displayTimer_ == -1.0f) displayTimer_ = 0.0f;
    }

    // The machine's dispatch (0x100144F0, now) and post (0x100144C0, at the next tick's drain)
    void dispatch(i32 event);
    void post(i32 event);
    void launchCredits();  // 0x10020F00: ending flag, then event 0x1B
    void saveAndGoToMainMenu();  // 0x10022080: the M17 endings' last step (GameFlowSession.cpp)

    // 0x10013B30: the machine's current (leaf) state is `state`
    bool currentIs(i32 state) const { return machine_.currentIs(state); }
    i32 current() const { return machine_.leaf(); }

    u32 flags() const { return flags_; }   // +0x84
    u32 firePlayers() const { return firePlayers_; }  // +0x2C: FIRe's players on (0x240: 6 and 9, a video's)
    void flagsToggle(u32 bits) { flags_ ^= bits; }

    // Other classes' direct writes to GF+0x84 (the trigger methods' `*flags |= bit` / `&= ~bit`)
    void flagsSet(u32 bits, bool on) { flags_ = on ? (flags_ | bits) : (flags_ & ~bits); }
    i32 mode() const { return mode_; }     // +0xDC: the load's mode (0 a new game, 1 continue, 2 rebirth...)
    bool loadFlagD8() const { return loadFlagD8_; }  // +0xD8 (a direct start's: no black at the SFX reset)
    u32 rule() const { return rule_; }     // +0xE0: the rebirth rule (0x6F)
    i32 mapId() const { return mapId_; }   // +0xA8: the current map (an EnumRef's value)
    u32 stateToLoad() const { return stateToLoad_; }  // +0xB0: the level state loaded last (or to load)
    void mapIdSet(i32 id) { mapId_ = id; }

    // +0xD4: the highest rabbids::MapOverwriter priority of the session (0xC's enter clears it)
    i32 priority() const { return priority_; }
    void prioritySet(i32 value) { priority_ = value; }

    // +0x88: the map type (4 until a MapOverwriter sets it)
    i32 mapType() const { return mapType_; }
    void mapTypeSet(i32 value) { mapType_ = value; }

    // 0x101A0BA0: the rebirth rule (+0xE0) from a rule number's bits (0x102439D0)
    void ruleSet(u32 bits) { rule_ = bits; }
    void rebirthRuleSet(i32 rule);  // 0x102439D0: authored rule number to flags
    void rebirthOverrideSet(i32 mapId, const KeyByMission& states);  // 0x101A0BD0
    void deathTriggersSet(std::vector<ai::Trigger> triggers);       // 0x101A0B70
    void specificRebirthCancel();  // 0x1019CB80 -> 0x1019CB20

    // FIRe's players (0x1019F8E0, 0x101A0990, 0x101A0940): Rabbids/Flow/GameFlow/GameFlow.cpp
    void firePlayersOff();
    void firePlayersSet(u32 mask);
    void firePlayersStep();
    bool loadingCineIs(const ActivatorEvent* event) const;
    void rebirthLoad();  // 0x101A0C70, also called by Exec_StartRebirthLoading (0x10022E70)

    // [I] The one flow (the universe's +0x10CC): the gamecode reaches it through the universe
    static GameFlow* instance();

    // +0xCC: the menus (0x101A16C0)
    MainMenu& mainMenu() { return mainMenu_; }

    // 0x1019CDE0 (the menu's ready state 0x101AC6C0, the direct start's enter): the local players
    void playersMake();

    // The event 0xE that enters state 0x16 (nothing in the shipped DLL posts it, docs/debug_features.md): the
    // window's F10 with ZD_DEBUG=menu. From play or the pause only
    bool debugMenuOpen();

    // 0x10123C00: the pause menu's RESTART: +0xD8 = 0, +0xD9 = 1 and the world's reinit
    void debugRestart();

    // 0x101A0760: back to the front end: event 0x14 posted; (in multiplayer the players' reset; in
    // single player the DRC manager's views (0x102E2950, 0x102E14E0): [I] not mirrored); from the
    // pause (0x15) +0x11E set, so its exit keeps the menu
    void quitToMenu();

private:
    void startScreenEnter();   // 0x1019F530
    void startScreenExit();    // 0x1019F610
    void startScreenUpdate();  // 0x1019F440
    void mainMenuUpdate(f32 dt);  // 0x1019E0E0

    // The handlers (Rabbids/Flow/GameFlow/GameFlowSession.cpp)
    void sessionSetUpEnter();   // 0x1019E490
    void sessionSetUpExit();    // 0x1019E4A0
    void loadingEnter();        // 0x1019E040
    void loadingExit();         // 0x1019E0B0
    void loadingUpdate();       // 0x1019DB90
    void loadingEndEnter();     // 0x1019DAE0
    void loadingEndExit();      // 0x1019DB40
    void loadingEndUpdate();    // 0x1019DA00
    void setUpEnter();          // 0x1019E370
    void setUpExit();           // 0x1019E470
    void setUpUpdate(f32 dt);   // 0x1019E2A0
    void directStartEnter();    // 0x1019CF30
    void directStartUpdate();   // 0x1019CEC0
    void inSessionEnter();      // 0x1019D1A0
    void inSessionExit();       // 0x1019D1C0
    void startEnter();          // 0x1019D320
    void startUpdate();         // 0x1019D310
    void playEnter();           // 0x1019F280
    void playUpdate(f32 dt);    // 0x1019EFF0
    void pauseEnter();          // 0x1019EF20
    void pauseExit();           // 0x1019EF80
    void pauseUpdate(f32 dt);   // 0x1019EEE0

    // State 0x16, the developer pause (Rabbids/Flow/GameFlow/GameFlowDeath.cpp)
    void debugPauseEnter();     // 0x1019D010
    void debugPauseExit();      // 0x1019D060
    void debugPauseUpdate();    // 0x1019CFE0
    void frontEndLoadEnter();   // 0x1019F710
    void frontEndLoadExit();    // 0x1019F7F0
    void frontEndLoadUpdate();  // 0x1019D6A0

    // The loading under a cinematic (Rabbids/Flow/GameFlow/GameFlow.cpp)
    bool loadingCineGuard() const;  // 0x1019D0D0 (play's event 9 to 0xE)
    void loadingCineAction();       // 0x1019D830
    bool frontEndCineGuard() const;  // 0x1019D150 (the menu's event 9 to 0xE)
    void frontEndCineAction();       // 0x1019D8D0, menu's intro/loading event
    void loadingCineEnter();        // 0x1019D7B0
    void loadingCineExit();         // 0x1019D7F0
    void loadingCineUpdate();       // 0x1019D710

    // The end of a life (Rabbids/Flow/GameFlow/GameFlowDeath.cpp).
    void creditsEnter();  // 0x1019E6B0
    void creditsExit();   // 0x1019E7F0
    void creditsUpdate(f32 dt);  // 0x1019E560
    void deathEnter();              // 0x1019EB40
    void deathExit();               // 0x1019EE40
    void deathUpdate(f32 dt);       // 0x1019E870
    void deathScreen(bool continueShown);  // 0x101A3D30

    // 0x101A03E0(kind, infected): the zombies' kills give (0, 1), the death state (0x1019EB40) the
    // actor's kind (vt+0x158: 2 killed by 0x210000, else 1) and infection (vt+0x154: killed by
    // 0x1210000), the playable actor's own (0x100ED727) (2, 0); once in a life. [I] The ordinary grab still
    // records through the death state (its 0x1008001 kill type gives the same infection)
    friend class PlayerController;
    friend class BehaviourGrab;
    friend class BehaviourCrouchGrab;
    friend class BehaviourLadderGrab;
    void deathBookkeeping(i32 kind, bool infected);

    // 0x1019CA30 (0xC's enter): the session's death bookkeeping and rebirth state cleared, the rule
    // back to 0x6F, the death's trigger list emptied
    void sessionReset();

    // The loading display's flags (+0x18..+0x20, 0x1019DAE0 / 0x1019DB40 / 0x1019DA00), which the
    // update shows on the main menu's movie (displayUpdate)
    void displayFlagsSet(bool loading);

    // 0x101A0D00's texts: when one of their flags changed (+0x1F), the loading, saving or debug
    // pages' screen through the main menu (0x101A4420, 0x101A48B0, 0x101A6BC0), the saving one held
    // for the universe's m_MinimumSavingDisplayDuration (+0x24)
    void displayUpdate(f32 dt);

    StateMachine machine_;  // +0x40 (the machine) and +0x58 (its context)

    // +0x0C: the loading cinematic's ActivatorEvent instance, selected by
    // 0x1019D830 from the game manager's ellipse list.
    struct LoadingCine {
        OBJ* object = nullptr;
        ActivatorEvent* instance = nullptr;
    };

    LoadingCine cine_;
    bool skipShown_ = false;  // +0x34: the "press to continue" shown
    MainMenu mainMenu_;  // GF+0xCC, 0x101A16C0's menu state machine
    bool pauseQuit_ = false;  // +0x11E: the pause quits to the menu (0x101A0760)
    i32 menuVolume_ = -1;     // +0x124: the volume kept while the window isn't active (0x1019E0E0)

    bool loadRequested_ = false;  // +0x00
    bool loaded_ = false;         // +0x01
    f32 loadingEndTime_ = 0;      // +0x04: TIME at the end of loading's enter
    bool loadingEndShown_ = false;  // +0x08: 1.5 s past it
    f32 setUpTime_ = 0;           // +0x10
    bool lifeEnded_ = false;      // +0x14

    // +0x15..+0x20: the loading and saving texts' state
    bool display15_ = false, display16_ = false, display17_ = false, display18_ = false, display19_ = false,
         display1A_ = false, display1B_ = false, display1C_ = false, display1D_ = false, display1E_ = false,
         displayDirty_ = false, display20_ = false;
    f32 displayTimer_ = -1.0f;    // +0x24
    u32 firePlayers_ = 0;         // +0x2C: FIRe's players on
    u32 pauseFirePlayers_ = 0;    // +0x30: saved while the pause menu is shown
    bool firePlayersOffPending_ = false;  // +0x35
    u32 firePlayersOffFrames_ = 0;        // +0x38
    u32 flags_ = 0;               // +0x84
    i32 mapType_ = 4;             // +0x88
    f32 clock_ = 0;               // +0x94: the flow's clock since the session began
    bool creditsEnding_ = false;  // +0x9C
    f32 creditsTime_ = 0;         // +0xA0
    i32 creditsFinished_ = 0;     // +0xA4
    f32 deathTime_ = 0;           // +0x98: the death screen's timer
    u32 deathBestBefore_ = 0;
    bool deathInfected_ = false;
    i32 mapId_ = 0;               // +0xA8 (an EnumRef: its value)
    u32 stateToLoad_ = 0;         // +0xB0: the level state to load
    i32 rebirthMapId_ = 0;        // +0xB4: EnumRef, 0 means LoadingManager's default
    KeyByMission rebirthStates_; // +0xBC
    std::vector<ai::Trigger> deathTriggers_;  // +0xE4
    i32 priority_ = 0;            // +0xD4
    bool loadFlagD8_ = false;     // +0xD8: the unpause's flag at loading's exit
    bool loadFlagD9_ = false;     // +0xD9
    i32 mode_ = 1;                // +0xDC
    u32 rule_ = kRuleDefault;     // +0xE0
};

// 0x101A13A0(mask): a button of the mask just pressed on a pad that exists and is in use (the pads'
// count, io::Interface vt+0xC: [I] the four XInput pads)
bool padsJustPressed(u32 mask);

// 0x101A4950: the skip button ("press to continue") of FIRe's player 9 shown or hidden
void skipButtonShow(bool on);

}  // namespace Rabbids
