#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Coop/CoopLink.h"

#include <cstdio>

#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/Loading/LoadingManager.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Triggers/ActivatorEvent.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Library/MsvcRuntime.h"

// The game flow's source (the class is in GameFlow.h): the state machine of the game's states, from the boot
// screens to the credits, and the parts of it that need only the flow's own fields. The handlers of a session
// are in GameFlowSession.cpp and those of the end of a life in GameFlowDeath.cpp. This file holds:
//   - the constructor (0x1019B040), which registers the machine's states and transitions; init (0x101A0870),
//     update (0x101A0D00), dispatch and post;
//   - displayUpdate: the loading and saving texts shown on the main menu's movie;
//   - directStartCheck (0x1019CAC0), levelChange (0x101A0C00) and the loading under a cinematic (state 0xE) with
//     its skip button (0x101A4950);
//   - FIRe's ten movie players, which the states switch on and off (0x1019F8E0, 0x101A0990, 0x101A0940).
// Was: game_flow.cpp, game_flow_level.cpp, game_flow_players.cpp.
// Specified by docs/gameplay/flow/campaign.md 2, docs/gameplay/flow/streaming.md 4 and docs/formats/fire.md 7.

namespace Rabbids {

namespace {

// The menus' bank (the player manager's m_LocalizationMenuBank): its file 7 holds the flow's texts. [I] The names
// are ours.
constexpr i32 kMenuBankTextFile = 7;
constexpr i32 kLoadingTextRank = 0x33;     // the loading text
constexpr i32 kSavingTextRank = 0x2B;      // the saving text
constexpr i32 kDebugPagesTextRank = 0x2A;  // the debug pages' text
constexpr i32 kSkipPromptTextRank = 0x25;  // the "press to continue" prompt of the skip button (0x101A4950)

// FIRe's movie players (docs/formats/fire.md 7): the game flow switches ten of them. [I] The names are ours.
constexpr u32 kFirePlayerCount = 10;
constexpr u32 kFirePlayerSkipButton = 9;           // the skip button's player (HUD_VIDEO, 0x101A4950)
constexpr u32 kFireVideoPlayers = 0x240;           // players 6 and 9, a video's (0x1019D7B0)
constexpr u32 kFirePlayersSingleMask = 0x3F6;      // the players that can be on (0x101A0990)
constexpr u32 kFirePlayersAsymmetricMask = 0x3D1;  // ... in the asymmetric multiplayer (0x101A0990)
constexpr u32 kFirePlayersOffPendingFrames = 2;    // updates before the players off are stepped (0x101A0D00)

// The load modes that play the loading cinematic (0x1019D0D0): modes 3 to 5, and any past the table of 8
// bytes (0x1019D148). [I] The names are ours.
constexpr i32 kLoadModeTableLast = 7;
constexpr i32 kLoadModeCineFirst = 3;
constexpr i32 kLoadModeCineLast = 5;

std::string menuBankText(i32 rank) {
    // The menus' bank's file 7 (the player manager's m_LocalizationMenuBank, 0x10006150 -> 0x1004EF70 ->
    // 0x10010D10): 0x33 the loading text, 0x2B the saving text, 0x2A the debug pages'
    const PlayerManager* playerManager = PlayerManager::instance();
    const u32 bank = playerManager ? playerManager->localizationMenuBank() : 0;

    return StringStruct::textOf(bank && g_ai_EngineInterface ? g_ai_EngineInterface->objectGet(bank) : nullptr,
                                kMenuBankTextFile, rank, 0);
}

// The press that ends the loading screen: a pad's button 2 just pressed (0x101A13A0(2)), or the
// keyboard table's slots 0, 0x65 and 0x63 (0x100015C0: Escape, Enter, the slot 0x63 key)
bool skipPressed() {
    return padsJustPressed(GameFlow::kPadMaskSkip) || slotKeyJustPressed(GameFlow::kSlotKeyEscape, false) ||
           slotKeyJustPressed(GameFlow::kSlotKeyEnter, false) || slotKeyJustPressed(GameFlow::kSlotKeyAlternate, false);
}

}  // namespace

GameFlow* GameFlow::instance() {
    Universe* universe = Universe::instance();

    return universe ? &universe->gameFlow() : nullptr;
}

// The constructor stays whole (about 190 lines): it mirrors the one routine 0x1019B040, which builds the machine
// in one go. Its states' lambdas all go through the local `state` helper, which keeps the two logging lambdas by
// value; a cut into one function per state group would have to hand that helper to every step (as a parameter or
// a member), which changes how it is called and so the compiled code. It is read as a list: a state is registered
// with `state(id, parent, enter, exit, update)`, and the transitions that leave it follow it.
GameFlow::GameFlow() {
    // 0x1019B040: the states (0x10013D80: id, parent, enter, exit, update) and transitions
    // (0x10013F00: from, to, event, action, guard), in the constructor's order; a parent's first child
    // is its default. [I] marks a handler that isn't mirrored (its state does nothing here).
    StateMachine& machine = machine_;
    auto logEnter = [this](i32 stateId) { flowLogAdd({FlowEvent::kEnter, stateId, machine_.event()}); };
    auto logExit = [this](i32 stateId) { flowLogAdd({FlowEvent::kExit, stateId, machine_.event()}); };

    auto state = [&](i32 id, i32 parent, StateMachine::Delegate enter, StateMachine::Delegate exit,
                     StateMachine::Delegate update) {
        machine.stateAdd(
            id, parent,
            [this, id, enter, logEnter](f32 dt) {
                logEnter(id);
                if (enter) enter(dt);
            },
            [this, id, exit, logExit](f32 dt) {
                logExit(id);
                if (exit) exit(dt);
            },
            update);
    };

    // The root, and the outgame under it: the boot screens, the logos, the outgame's load, the wait for the
    // user, the start screen and the main menu
    state(kRoot, -1, {}, {}, {});
    machine.transitionAdd(kRoot, kDirectStart, kEventDirectStart);
    machine.transitionAdd(kRoot, kStepOut, kEventStepOut);

    state(
        kOutgame, kRoot, [this](f32) { flags_ |= kFlagOutgame; },  // 0x1019E540
        [this](f32) { flags_ &= ~kFlagOutgame; },                  // 0x1019E550
        {});

    state(kBootScreens, kOutgame, {}, {}, {});

    state(kLogos, kBootScreens, {}, {}, [this](f32) {
        // 0x1019D290: the EXE's BootSequence has already finished by the time
        // the gamecode starts. Bit 0x400 holds this state; otherwise event 6
        // is posted for the next machine tick.
        if (!(flags_ & kFlagLogosHold)) post(kEventBootDone);
    });

    machine.transitionAdd(kLogos, kOutgameLoad, kEventBootDone);

    state(
        kOutgameLoad, kBootScreens,
        [](f32) {
            // 0x1019D6B0: clear the session-kit list, then request the
            // universe's m_OutgameWog with mode 1 and WOR_Reinit on commit.
            if (Universe* universe = Universe::instance()) {
                universe->loading().kitsSet({});
                universe->loading().request(universe->loading().outgameWog(), 1, false);
            }
        },
        {},
        [](f32) {
            // 0x1019D6A0 -> 0x1019F950: only leave after the state is
            // loaded and the save manager's request machine is idle.
            if (Universe* universe = Universe::instance())
                if (universe->loading().isLoaded(universe->loading().outgameWog()) && !universe->saves().busy())
                    universe->gameFlow().post(kEventOutgameLoaded);
        });
    machine.transitionAdd(kOutgameLoad, kUserWait, kEventOutgameLoaded);

    state(
        kUserWait, kBootScreens,
        [this](f32) {
            // 0x1019D2F0: all ten FIRe players off; SaveManager event 6
            // (0x101BCAC0).
            firePlayersOff();
            if (Universe* universe = Universe::instance()) universe->saves().activate();
        },
        {},
        [this](f32) {
            // 0x1019D2B0: event 0x19 once the EXE's boot sequence is done (bootEnvironment vt+0x38,
            // 0xB95950) and the save manager isn't busy (0x101BD0E0)
            const bool ready = !g_bootEnvironment_Interface || g_bootEnvironment_Interface->sequenceReady();
            Universe* universe = Universe::instance();
            const bool busy = universe && universe->saves().busy();

            if (ready && !busy) post(kEventNext);
        });

    // 0x1019F660 -> 0x101BD090: to the main menu (whose start screen the menu shows, 0x101AEB30) while
    // the save manager's machine is in its state 6 (entered by this state's event 6, 0x101BCAC0;
    // docs/deviations.md T123), else to the game flow's own start screen
    machine.transitionAdd(kUserWait, kMainMenu, kEventNext, [] {
        Universe* universe = Universe::instance();

        return universe && universe->saves().active();
    });

    machine.transitionAdd(kUserWait, kStartScreen, kEventNext);

    state(
        kStartScreen, kBootScreens, [this](f32) { startScreenEnter(); }, [this](f32) { startScreenExit(); },
        [this](f32) { startScreenUpdate(); });
    machine.transitionAdd(kStartScreen, kMainMenu, kEventNext);

    state(
        kMainMenu, kOutgame,
        [this](f32) {
            // 0x1019E270: single player (+0x84 bit 6 cleared), +0x14 cleared, the menu reset and
            // started (0x101AFF50(1))
            flags_ &= ~kFlagMultiplayer;
            lifeEnded_ = false;
            mainMenu_.reset(true);
        },
        [this](f32) { mainMenu_.sessionExit(); },  // 0x1019E290 -> 0x101B0160
        [this](f32 dt) { mainMenuUpdate(dt); });

    // 0x1019B040: the single-player menu enters the loading child under its cinematic when
    // 0x1019D150 lets it, selecting the universe's intro or loading event first; else the
    // loading itself (0xB to 0xD on 9, no guard and no action)
    machine.transitionAdd(
        kMainMenu, kLoadingCine, kEventLevelChange, [this] { return frontEndCineGuard(); },
        [this](f32) { frontEndCineAction(); });
    machine.transitionAdd(kMainMenu, kLoading, kEventLevelChange);
    machine.transitionAdd(kMainMenu, kOverlay, kEventOverlay);

    // The session's set-up and its loading (with the loading under a cinematic, 0xE), the set-up and the direct
    // start
    state(kSessionSetUp, kRoot, [this](f32) { sessionSetUpEnter(); }, [this](f32) { sessionSetUpExit(); }, {});
    machine.transitionAdd(kSessionSetUp, kOutgameLoad, kEventOutgameReload);

    state(
        kLoading, kSessionSetUp, [this](f32) { loadingEnter(); }, [this](f32) { loadingExit(); },
        [this](f32) { loadingUpdate(); });
    machine.transitionAdd(kLoading, kSetUp, kEventLoaded);

    state(
        kLoadingEnd, kLoading, [this](f32) { loadingEndEnter(); }, [this](f32) { loadingEndExit(); },
        [this](f32) { loadingEndUpdate(); });

    state(
        kLoadingCine, kLoading, [this](f32) { loadingCineEnter(); }, [this](f32) { loadingCineExit(); },
        [this](f32) { loadingCineUpdate(); });
    machine.transitionAdd(kLoadingCine, kLoadingEnd, kEventNext);

    state(
        kSetUp, kSessionSetUp, [this](f32) { setUpEnter(); }, [this](f32) { setUpExit(); },
        [this](f32 dt) { setUpUpdate(dt); });
    machine.transitionAdd(kSetUp, kStart, kEventSetUpDone);

    state(kDirectStart, kSessionSetUp, [this](f32) { directStartEnter(); }, {}, [this](f32) { directStartUpdate(); });
    machine.transitionAdd(kDirectStart, kLoading, kEventLevelChange);

    // In session: the start, play, the pause, the developer pause, the in-game menu, the overlay and the end of a
    // life (the death screen and the credits)
    state(kInSession, kRoot, [this](f32) { inSessionEnter(); }, [this](f32) { inSessionExit(); }, {});
    machine.transitionAdd(
        kInSession, kLoadingCine, kEventLevelChange, [this] { return loadingCineGuard(); },
        [this](f32) { loadingCineAction(); });
    machine.transitionAdd(kInSession, kLoading, kEventLevelChange);
    machine.transitionAdd(kInSession, kOutgameLoad, kEventOutgameReload);  // [I] the action 0x1019F3C0
    machine.transitionAdd(kInSession, kCredits, kEventCredits);
    machine.transitionAdd(kInSession, kDeathScreen, kEventDeath);

    state(kStart, kInSession, [this](f32) { startEnter(); }, {}, [this](f32) { startUpdate(); });
    machine.transitionAdd(kStart, kPlay, kEventStartDone);

    state(kPlay, kInSession, [this](f32) { playEnter(); }, {}, [this](f32 dt) { playUpdate(dt); });
    machine.transitionAdd(kPlay, kPause, kEventPause);
    machine.transitionAdd(kPlay, kBackpackPause, kEventBackpackPause);
    machine.transitionAdd(kPlay, kInGameMenu, kEventInGameMenu);
    machine.transitionAdd(kPlay, kOverlay, kEventOverlay);
    machine.transitionAdd(kPlay, kFrontEndLoad, kEventQuitToMenu);  // [I] the action 0x1019F3C0

    state(
        kPause, kInSession, [this](f32) { pauseEnter(); }, [this](f32) { pauseExit(); },
        [this](f32 dt) { pauseUpdate(dt); });
    machine.transitionAdd(kPause, kPlay, kEventResume);
    machine.transitionAdd(kPause, kFrontEndLoad, kEventQuitToMenu);
    machine.transitionAdd(kPause, kBackpackPause, kEventBackpackPause);
    machine.transitionAdd(kPause, kOverlay, kEventOverlay);

    state(
        kBackpackPause, kInSession, [this](f32) { debugPauseEnter(); }, [this](f32) { debugPauseExit(); },
        [this](f32) { debugPauseUpdate(); });  // 0x1019D010 / 0x1019D060 / 0x1019CFE0: the developer pause
    machine.transitionAdd(kBackpackPause, kPlay, kEventResume);
    machine.transitionAdd(kBackpackPause, kFrontEndLoad, kEventQuitToMenu);

    state(kInGameMenu, kInSession, {}, {}, {});  // [I] 0x1019CFC0 / 0x1019CFD0 / 0x1019CFA0
    machine.transitionAdd(kInGameMenu, kPlay, kEventInGameMenuClose);
    machine.transitionAdd(kInGameMenu, kFrontEndLoad, kEventQuitToMenu);

    state(kState18, kInSession, {}, {}, {});  // [I] 0x1019F890
    machine.transitionAdd(kState18, kFrontEndLoad, kEventQuitToMenu);
    machine.transitionAdd(kInSession, kState18, kEventState18);

    state(kOverlay, kInSession, {}, {}, {});  // [I] 0x1019F6C0 / 0x1019F6F0 / 0x1019F680
    machine.transitionAdd(kOverlay, kPlay, kEventResume);
    machine.transitionAdd(kOverlay, kMainMenu, kEventOverlayClose);
    machine.transitionAdd(kOverlay, kPause, kEventPause);

    state(kLifeEnd, kInSession, [this](f32) { flags_ |= kFlagLifeEnd; }, {}, {});  // 0x1019E860; exit 0x1019F8A0
    machine.transitionAdd(kLifeEnd, kFrontEndLoad, kEventQuitToMenu);
    machine.transitionAdd(kLifeEnd, kRoundEnd, kEventRoundEnd);

    state(
        kDeathScreen, kLifeEnd, [this](f32) { deathEnter(); }, [this](f32) { deathExit(); },
        [this](f32 dt) { deathUpdate(dt); });

    state(
        kCredits, kLifeEnd, [this](f32) { creditsEnter(); }, [this](f32) { creditsExit(); },
        [this](f32 dt) { creditsUpdate(dt); });

    state(kRoundEnd, kInSession, {}, {}, {});  // [I] 0x1019E500 / 0x1019E4B0
    machine.transitionAdd(kRoundEnd, kFrontEndLoad, kEventQuitToMenu);

    // The front end's load, and the state that steps out of the direct start
    state(
        kFrontEndLoad, kRoot, [this](f32) { frontEndLoadEnter(); }, [this](f32) { frontEndLoadExit(); },
        [this](f32) { frontEndLoadUpdate(); });
    machine.transitionAdd(kFrontEndLoad, kMainMenu, kEventOutgameLoaded);

    state(kStepOut, kRoot, {}, {}, {});

    // The fields (+0x84 0, +0xD4 0, +0xD8 0; +0xCC the main menu, 0x101A16C0: [I] not made here;
    // +0x88 4, +0xFC..+0x114: [I] not read here)
    flags_ = 0;
    priority_ = 0;
    loadFlagD8_ = false;
    loadFlagD9_ = false;
    mapType_ = 4;
    // (vt+0x90 of ai::EngineInterface at the end: [I] not mirrored)
}

void GameFlow::init() {
    // 0x101A0870
    flags_ = 0;
    displayDirty_ = displayDirty_ || display1C_;
    display1C_ = false;
    display17_ = false;
    display16_ = false;
    display15_ = false;
    mapId_ = 0;        // +0xA8 (the EnumRef cleared: 0x1001D840 on +0xBC's, [I] the map's)
    stateToLoad_ = 0;  // +0xB0
    rebirthMapId_ = 0;
    rebirthStates_ = {};
    deathTriggers_.clear();
    machine_.reset();  // 0x100143D0: the machine stopped (the exits to state 2) ...
    machine_.start();  // ... and started (0x10014660)
    // (0x101FFEF0: nothing; +0xF4, +0xFC..+0x10C, +0x120: [I] not read here)
}

void GameFlow::update(f32 dt) {
    // 0x101A0D00: (the universe's +0x1122 debug text, not mirrored) the clock, the machine's tick
    clock_ += dt;
    machine_.tick(dt);
    firePlayersStep();  // (+0x35, +0x38)

    // [I] The GamePad movies' text set-ups (0x101A0A40 while +0x15..+0x17 aren't all set:
    // initMenuDRCTextEvent, initHUDCommanderTextEvent, initDRCApplicationTextEvent) aren't mirrored
    displayUpdate(dt);
    // (the online overlay's check 0x101A10E0: [I] not mirrored)
}

void GameFlow::displayUpdate(f32 dt) {
    // 0x101A0D00 from +0x1F (the main menu, +0xCC, is always made here)
    if (!displayDirty_) return;

    bool shown = false;
    if (displayTimer_ != -1.0f) displayTimer_ += dt;
    const bool paused = (flags_ & kFlagPaused) != 0;

    if (!display1A_) {
        // Not saving: once the saving screen has had its time, the loading screen while a load runs
        // (+0x18: the loading states'; +0x19: a door waiting for its room) outside the pause, the full
        // screen in the loading states (+0x20); else both screens hidden
        const Universe* universe = Universe::instance();
        if (universe && universe->minimumSavingDisplayDuration() <= displayTimer_) displayTimer_ = -1.0f;

        if (displayTimer_ == -1.0f) {
            if (display1C_) {
                mainMenu_.loadingScreenShow(false, menuBankText(kDebugPagesTextRank));  // the debug pages (0x101A1450)
            } else if ((display18_ || display19_) && !paused) {
                mainMenu_.loadingScreenShow(display20_, menuBankText(kLoadingTextRank));
            } else if (display1D_ && display1E_ && !paused) {
                // [I] The special doors' text (rank 0x32 with their +0x28, 0x101A1470 / 0x101A1500): the
                // special doors aren't mirrored, so their flags stay clear
                shown = true;
            } else {
                mainMenu_.loadingScreensHide();
            }

            display1B_ = false;
        }
    } else if (!display1B_) {
        // Saving (+0x1A, 0x101A14B0): the saving screen once
        mainMenu_.savingScreenShow(paused, menuBankText(kSavingTextRank));
        display1B_ = true;
    }

    displayDirty_ = displayTimer_ != -1.0f || shown;
}

void GameFlow::directStartCheck() {
    // 0x1019CAC0
    if (flags_ & kFlagLoading) return;
    if (Universe* universe = Universe::instance()) universe->loading().loadedTake();  // 0x101B1E50

    const bool unpauseFlag = loadFlagD9_;
    loadFlagD9_ = false;
    loadFlagD8_ = !unpauseFlag;

    if (machine_.currentIs(kDirectStart)) dispatch(kEventStepOut);
    dispatch(kEventDirectStart);
}

void GameFlow::dispatch(i32 event) {
    flowLogAdd({FlowEvent::kEvent, event, 1});
    machine_.dispatch(event);
}

void GameFlow::post(i32 event) {
    flowLogAdd({FlowEvent::kEvent, event, 0});
    machine_.post(event);
}

// The game flow's level change (docs/gameplay/flow/streaming.md 4): another level state asked for
// (event 9), and the loading under a cinematic (0xE) with its "press to continue".

// 0x101A4950: the skip button: FIRe's player 9 (HUD_VIDEO) DisplaySkipButtonEvent with "1" and "4"
// (shown) or "0" and "10" (hidden), and the prompt, the players list's menu bank's (+0x1000) file 7,
// entry 0x25 (0x10010D10); the flow's log notes it too (tools)
void skipButtonShow(bool on) {
    if (g_FIRe_FIRe_Interface) {
        const PlayerManager* playerManager = PlayerManager::instance();
        StringStruct prompt;
        prompt.owner = playerManager ? playerManager->localizationMenuBank() : 0;
        prompt.txtRank = kMenuBankTextFile;
        prompt.txdRank = kSkipPromptTextRank;
        prompt.subRank = 0;
        const std::string text = prompt.text();
        const char* argv[3] = {on ? "1" : "0", on ? "4" : "10", text.c_str()};
        g_FIRe_FIRe_Interface->eventCall(kFirePlayerSkipButton, "DisplaySkipButtonEvent", 3, argv);
    }

    FlowEvent entry{FlowEvent::kNote};
    std::snprintf(entry.text, sizeof(entry.text), "loading: the skip button %s", on ? "shown" : "hidden");
    flowLogAdd(entry);
}

bool padsJustPressed(u32 mask) {
    // 0x101A13A0: each pad that exists and is in use (io::Interface vt+0x2C, +0x64), its just-pressed
    // test (+0xA4) with the mask
    if (!g_io_Interface) return false;

    for (i32 pad = 0; pad < GameFlow::kPadCount; pad++)
        if (g_io_Interface->padExists(pad) && g_io_Interface->padInUse(pad) &&
            g_io_Interface->padJustPressed(pad, mask))
            return true;

    return false;
}

void GameFlow::levelChange(u32 state, i32 mapId, i32 mode, bool postIt) {
    // Ours (co-op): a session's host names the change to the guests; a guest makes the host's only (CoopLink.h)
    if (!CoopLink::levelChangeGate(state, mapId, mode)) return;

    // 0x101A0C00
    mode_ = mode;  // +0xDC
    loadFlagD8_ = false;  // +0xD8
    loadFlagD9_ = false;  // +0xD9
    stateToLoad_ = state;  // +0xB0
    mapId_ = mapId;  // +0xA8 (the EnumRef copied, 0x102FE270)

    FlowEvent entry{FlowEvent::kNote};
    std::snprintf(entry.text, sizeof(entry.text), "level change: %08X, map %d, mode %d", state, mapId, mode);
    flowLogAdd(entry);

    if (postIt)
        post(kEventLevelChange);
    else
        dispatch(kEventLevelChange);

    // 0x10298CC0: the dialogues ended, their subtitles, voice and cinematic line
    if (DialogManager* dialogs = DialogManager::instance()) dialogs->cineEnd();
}

bool GameFlow::loadingCineGuard() const {
    // 0x1019D0D0: the game manager with a loading cinematic (m_EllipseList, GM+0xE8), a load of mode 3,
    // 4 or 5 (or past 7: the table's bytes at 0x1019D148), and player 0 alive (0x102DBCF0(0), its
    // player's 0x1019A350: the actor's health above 0) or no such player
    const GameManager* gameManager = GameManager::instance();
    if (!gameManager || gameManager->ellipseList().empty()) return false;

    if (mode_ >= 0 && mode_ <= kLoadModeTableLast && !(mode_ >= kLoadModeCineFirst && mode_ <= kLoadModeCineLast))
        return false;

    const PlayerManager* playerManager = PlayerManager::instance();
    const Player* player = playerManager ? playerManager->player(0) : nullptr;
    if (!player) return true;

    return player->actor && player->actor->alive();
}

void GameFlow::loadingCineAction() {
    // 0x1019D830: one of the game manager's loading cinematics, at random past the first when it has
    // more than one (the generator's step % (count - 1)); its object's AI modifier's instance (OBJ_MDFGet
    // 0x45 rank 0, ai::EngineInterface vt+0x2C) into +0xC
    const GameManager* gameManager = GameManager::instance();
    const std::vector<u32>& cinematics = gameManager->ellipseList();
    const size_t index = cinematics.size() > 1 ? size_t(i32(g_zd_Random.step()) % i32(cinematics.size() - 1)) : 0;

    cine_ = {};
    cine_.object = cinematics[index] ? g_ai_EngineInterface->levelObjectGet(cinematics[index]) : nullptr;
    cine_.instance = cine_.object ? instanceOf<ActivatorEvent>(cine_.object) : nullptr;
}

bool GameFlow::frontEndCineGuard() const {
    // 0x1019D150: not in multiplayer (+0x84 bit 6), not the menu's +0xB4, and a new game (the
    // menu's +0xEC) or a save without a new character (the save manager's +0xB00, 0x101BD1A0). So
    // a Continue from a save made at a death (the rebirth's state, a new character) loads with no
    // loading cinematic: the rebirth's film is the first video. (+0xB4 is set only by the
    // developers' level list, 0x101AC930 -> 0x101AFEE0; the menu's reset, 0x101AFF50, clears it: 0
    // unless ZD_MAP_LAUNCHER's list chose the game)
    if (flags_ & kFlagMultiplayer) return false;
    if (mainMenu_.developerList()) return false;
    if (mainMenu_.newGame()) return true;

    const Universe* universe = Universe::instance();

    return !(universe && universe->saves().newCharacter());
}

void GameFlow::frontEndCineAction() {
    // 0x1019D8D0: the menu's +0xEC is 1 after a new game, 0 after
    // continue. Universe+0x50 is m_IntroCine, +0x54 m_LoadingCine.
    const Universe* universe = Universe::instance();
    const u32 key = universe ? (mainMenu_.newGame() ? universe->introCine() : universe->loadingCine()) : 0;

    cine_ = {};
    cine_.object = key && g_ai_EngineInterface ? g_ai_EngineInterface->levelObjectGet(key) : nullptr;
    cine_.instance = cine_.object ? instanceOf<ActivatorEvent>(cine_.object) : nullptr;
}

void GameFlow::loadingCineEnter() {
    // 0x1019D7B0: apply the cinematic, omit the game players' cameras from
    // the viewport layout during this loading screen, then show FIRe's video
    // players.
    if (cine_.object) g_AIFunctionTable->OBJ_ControlApplySet(cine_.object, 1);

    if (ViewportManager* views = ViewportManager::instance()) {
        views->flags |= ViewportManager::kFlagCamerasLeftOut;
        views->layout();
    }

    firePlayersSet(kFireVideoPlayers);
}

void GameFlow::loadingCineExit() {
    // 0x1019D7F0: restore the player camera layout and hide the skip button.
    cine_ = {};

    if (ViewportManager* views = ViewportManager::instance()) {
        views->flags &= ~ViewportManager::kFlagCamerasLeftOut;
        views->layout();
    }

    if (skipShown_) {
        skipShown_ = false;
        skipButtonShow(false);
    }
}

void GameFlow::loadingCineUpdate() {
    // 0x1019D710: once loaded (+1) with a cinematic the player can skip: the skip button shown once,
    // and a press hides it and ends the screen; the cinematic over ends it too (event 0x19)
    if (loaded_ && (CoopLink::areaReleased() || (CoopLink::active() && !cine_.instance))) {
        if (cine_.instance && !cine_.instance->over()) cine_.instance->cancel();
        post(kEventNext);
        return;
    }
    bool skipped = false;

    if (loaded_ && cine_.instance && cine_.instance->userCanSkip()) {
        if (!skipShown_) {
            skipShown_ = true;
            skipButtonShow(true);
        }

        if (skipPressed()) {
            skipShown_ = false;
            skipButtonShow(false);

            // [I] The PC's player-manager skip path (0x10289910 -> 0x10289730)
            // dispatches event 6 to the activator; the flow's own
            // 0x1019D710 only posts 0x19. Our loading cinematic is not in
            // the player manager's current slot, so deliver that event here.
            cine_.instance->cancel();
            skipped = true;
        }
    }

    if ((cine_.instance && cine_.instance->over()) || skipped) post(kEventNext);
}

bool GameFlow::loadingCineIs(const ActivatorEvent* event) const { return event && cine_.instance == event; }

// The game flow's FIRe players (docs/formats/fire.md 7): which of FIRe's ten movie players run and
// draw, as the states switch them.
void GameFlow::firePlayersOff() {
    // 0x1019F8E0, from the direct start's enter (0x1019CF30): every one of FIRe's ten players
    // stopped (its movie's flag 4, vt+0x30), inactive (vt+0x20), flag 0x80 set (vt+0x1C), not drawn
    // (vt+0x28), its movie's flag 2 cleared (vt+0x3C); the mask of those on (+0x2C) cleared
    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) {
        for (u32 i = 0; i < kFirePlayerCount; i++) {
            fire->movieRunSet(i, false);  // vt+0x30
            fire->playerActiveSet(i, false);  // vt+0x20
            fire->playerFlag80Set(i, true);  // vt+0x1C
            fire->playerDrawnSet(i, false);  // vt+0x28
            fire->movieFlag2Set(i, false);  // vt+0x3C
        }
    }

    firePlayers_ = 0;  // (+0x2C; +0x30 too)
}

void GameFlow::firePlayersSet(u32 mask) {
    // 0x101A0990: the players of the mask (& 0x3F6, or & 0x3D1 in the asymmetric multiplayer) drawn
    // and the others not (vt+0x28); those drawn also run (vt+0x30) and are active (vt+0x20). Only
    // when the mask changed. Each player off sets +0x35 and clears +0x38, each on clears +0x35: so
    // +0x35 is the last one's (player 9's), and the update steps the players off with
    // firePlayersStep while it's set
    mask &= (flags_ & kFlagMultiplayer) ? kFirePlayersAsymmetricMask : kFirePlayersSingleMask;
    if (firePlayers_ == mask) return;
    firePlayers_ = mask;

    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;

    for (u32 i = 0; i < kFirePlayerCount; i++) {
        const bool on = (mask >> i) & 1;
        if (fire) fire->playerDrawnSet(i, on);  // vt+0x28

        if (on) {
            firePlayersOffPending_ = false;

            if (fire) {
                fire->movieRunSet(i, true);  // vt+0x30
                fire->playerActiveSet(i, true);  // vt+0x20
            }
        } else {
            firePlayersOffPending_ = true;
            firePlayersOffFrames_ = 0;
        }
    }
}

void GameFlow::firePlayersStep() {
    // 0x101A0D00's: with +0x35, past two updates 0x101A0940 (each player's run, vt+0x30, and active,
    // vt+0x20, set to its bit of the mask), and the count (+0x38) on
    if (!firePlayersOffPending_) return;

    if (firePlayersOffFrames_ > kFirePlayersOffPendingFrames)
        if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface)
            for (u32 i = 0; i < kFirePlayerCount; i++) {
                const bool on = (firePlayers_ >> i) & 1;
                fire->movieRunSet(i, on);
                fire->playerActiveSet(i, on);
            }

    firePlayersOffFrames_++;
}

}  // namespace Rabbids
