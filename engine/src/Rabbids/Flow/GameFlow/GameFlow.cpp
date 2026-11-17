#include "Rabbids/Flow/GameFlow/GameFlow.h"

#include <cstdio>

#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/Loading/LoadingManager.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/UserInterface/StringStruct.h"
#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/Triggers/ActivatorEvent.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Library/MsvcRuntime.h"

// GameFlow (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   game_flow.cpp                  (no class of its own)
//   game_flow_level.cpp            (no class of its own)
//   game_flow_players.cpp          (no class of its own)

namespace Rabbids {

GameFlow* GameFlow::instance() {
    Universe* u = Universe::instance();
    return u ? &u->gameFlow() : nullptr;
}

GameFlow::GameFlow() {
    // 0x1019B040: the states (0x10013D80: id, parent, enter, exit, update) and transitions
    // (0x10013F00: from, to, event, action, guard), in the constructor's order; a parent's first child
    // is its default. [I] marks a handler that isn't mirrored (its state does nothing here).
    StateMachine& m = machine_;
    auto logEnter = [this](i32 s) { flowLogAdd({FlowEvent::kEnter, s, machine_.event()}); };
    auto logExit = [this](i32 s) { flowLogAdd({FlowEvent::kExit, s, machine_.event()}); };

    auto state = [&](i32 id, i32 parent, StateMachine::Delegate enter, StateMachine::Delegate exit,
                     StateMachine::Delegate update) {
        m.stateAdd(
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

    state(kRoot, -1, {}, {}, {});
    m.transitionAdd(kRoot, kDirectStart, 0x16);
    m.transitionAdd(kRoot, kStepOut, 0x17);
    state(
        kOutgame, kRoot, [this](f32) { flags_ |= kFlagOutgame; },  // 0x1019E540
        [this](f32) { flags_ &= ~kFlagOutgame; },                  // 0x1019E550
        {});
    state(kBootScreens, kOutgame, {}, {}, {});
    state(kLogos, kBootScreens, {}, {}, [this](f32) {
        // 0x1019D290: the EXE's BootSequence has already finished by the time
        // the gamecode starts. Bit 0x400 holds this state; otherwise event 6
        // is posted for the next machine tick.
        if (!(flags_ & 0x400u)) post(6);
    });

    m.transitionAdd(kLogos, kOutgameLoad, 6);
    state(
        kOutgameLoad, kBootScreens,
        [](f32) {
            // 0x1019D6B0: clear the session-kit list, then request the
            // universe's m_OutgameWog with mode 1 and WOR_Reinit on commit.
            if (Universe* u = Universe::instance()) {
                u->loading().kitsSet({});
                u->loading().request(u->loading().outgameWog(), 1, false);
            }
        },
        {},
        [](f32) {
            // 0x1019D6A0 -> 0x1019F950: only leave after the state is
            // loaded and the save manager's request machine is idle.
            if (Universe* u = Universe::instance())
                if (u->loading().isLoaded(u->loading().outgameWog()) && !u->saves().busy()) u->gameFlow().post(7);
        });

    m.transitionAdd(kOutgameLoad, kUserWait, 7);
    state(
        kUserWait, kBootScreens,
        [this](f32) {
            // 0x1019D2F0: all ten FIRe players off; SaveManager event 6
            // (0x101BCAC0).
            firePlayersOff();
            if (Universe* u = Universe::instance()) u->saves().activate();
        },
        {},
        [this](f32) {
            // 0x1019D2B0: event 0x19 once the EXE's boot sequence is done (bootEnvironment vt+0x38,
            // 0xB95950) and the save manager isn't busy (0x101BD0E0)
            const bool ready = !g_bootEnvironment_Interface || g_bootEnvironment_Interface->sequenceReady();
            Universe* u = Universe::instance();
            const bool busy = u && u->saves().busy();

            if (ready && !busy) post(0x19);
        });

    // 0x1019F660 -> 0x101BD090: to the main menu (whose start screen the menu shows, 0x101AEB30) while
    // the save manager's machine is in its state 6 (entered by this state's event 6, 0x101BCAC0;
    // docs/deviations.md T123), else to the game flow's own start screen
    m.transitionAdd(kUserWait, kMainMenu, 0x19, [] {
        Universe* u = Universe::instance();
        return u && u->saves().active();
    });

    m.transitionAdd(kUserWait, kStartScreen, 0x19);
    state(
        kStartScreen, kBootScreens, [this](f32) { startScreenEnter(); }, [this](f32) { startScreenExit(); },
        [this](f32) { startScreenUpdate(); });
    m.transitionAdd(kStartScreen, kMainMenu, 0x19);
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
    m.transitionAdd(
        kMainMenu, kLoadingCine, 9, [this] { return frontEndCineGuard(); }, [this](f32) { frontEndCineAction(); });
    m.transitionAdd(kMainMenu, kLoading, 9);
    m.transitionAdd(kMainMenu, kOverlay, 0x12);
    state(kSessionSetUp, kRoot, [this](f32) { sessionSetUpEnter(); }, [this](f32) { sessionSetUpExit(); }, {});
    m.transitionAdd(kSessionSetUp, kOutgameLoad, 0x18);
    state(
        kLoading, kSessionSetUp, [this](f32) { loadingEnter(); }, [this](f32) { loadingExit(); },
        [this](f32) { loadingUpdate(); });
    m.transitionAdd(kLoading, kSetUp, 0xA);
    state(
        kLoadingEnd, kLoading, [this](f32) { loadingEndEnter(); }, [this](f32) { loadingEndExit(); },
        [this](f32) { loadingEndUpdate(); });
    state(
        kLoadingCine, kLoading, [this](f32) { loadingCineEnter(); }, [this](f32) { loadingCineExit(); },
        [this](f32) { loadingCineUpdate(); });
    m.transitionAdd(kLoadingCine, kLoadingEnd, 0x19);

    state(
        kSetUp, kSessionSetUp, [this](f32) { setUpEnter(); }, [this](f32) { setUpExit(); },
        [this](f32 dt) { setUpUpdate(dt); });
    m.transitionAdd(kSetUp, kStart, 0xB);
    state(kDirectStart, kSessionSetUp, [this](f32) { directStartEnter(); }, {}, [this](f32) { directStartUpdate(); });
    m.transitionAdd(kDirectStart, kLoading, 9);
    state(kInSession, kRoot, [this](f32) { inSessionEnter(); }, [this](f32) { inSessionExit(); }, {});
    m.transitionAdd(
        kInSession, kLoadingCine, 9, [this] { return loadingCineGuard(); }, [this](f32) { loadingCineAction(); });
    m.transitionAdd(kInSession, kLoading, 9);
    m.transitionAdd(kInSession, kOutgameLoad, 0x18);  // [I] the action 0x1019F3C0
    m.transitionAdd(kInSession, kCredits, 0x1B);
    m.transitionAdd(kInSession, kDeathScreen, 0x15);
    state(kStart, kInSession, [this](f32) { startEnter(); }, {}, [this](f32) { startUpdate(); });
    m.transitionAdd(kStart, kPlay, 0xC);
    state(kPlay, kInSession, [this](f32) { playEnter(); }, {}, [this](f32 dt) { playUpdate(dt); });
    m.transitionAdd(kPlay, kPause, 0xD);
    m.transitionAdd(kPlay, kBackpackPause, 0xE);
    m.transitionAdd(kPlay, kInGameMenu, 0xF);
    m.transitionAdd(kPlay, kOverlay, 0x12);
    m.transitionAdd(kPlay, kFrontEndLoad, 0x14);  // [I] the action 0x1019F3C0

    state(
        kPause, kInSession, [this](f32) { pauseEnter(); }, [this](f32) { pauseExit(); },
        [this](f32 dt) { pauseUpdate(dt); });
    m.transitionAdd(kPause, kPlay, 0x13);
    m.transitionAdd(kPause, kFrontEndLoad, 0x14);
    m.transitionAdd(kPause, kBackpackPause, 0xE);
    m.transitionAdd(kPause, kOverlay, 0x12);
    state(
        kBackpackPause, kInSession, [this](f32) { debugPauseEnter(); }, [this](f32) { debugPauseExit(); },
        [this](f32) { debugPauseUpdate(); });  // 0x1019D010 / 0x1019D060 / 0x1019CFE0: the developer pause
    m.transitionAdd(kBackpackPause, kPlay, 0x13);
    m.transitionAdd(kBackpackPause, kFrontEndLoad, 0x14);
    state(kInGameMenu, kInSession, {}, {}, {});  // [I] 0x1019CFC0 / 0x1019CFD0 / 0x1019CFA0
    m.transitionAdd(kInGameMenu, kPlay, 0x10);
    m.transitionAdd(kInGameMenu, kFrontEndLoad, 0x14);
    state(kState18, kInSession, {}, {}, {});  // [I] 0x1019F890
    m.transitionAdd(kState18, kFrontEndLoad, 0x14);
    m.transitionAdd(kInSession, kState18, 0x11);
    state(kOverlay, kInSession, {}, {}, {});  // [I] 0x1019F6C0 / 0x1019F6F0 / 0x1019F680

    m.transitionAdd(kOverlay, kPlay, 0x13);
    m.transitionAdd(kOverlay, kMainMenu, 0x1C);
    m.transitionAdd(kOverlay, kPause, 0xD);
    state(kLifeEnd, kInSession, [this](f32) { flags_ |= 8u; }, {}, {});  // 0x1019E860; exit 0x1019F8A0
    m.transitionAdd(kLifeEnd, kFrontEndLoad, 0x14);
    m.transitionAdd(kLifeEnd, kRoundEnd, 0x1A);
    state(
        kDeathScreen, kLifeEnd, [this](f32) { deathEnter(); }, [this](f32) { deathExit(); },
        [this](f32 dt) { deathUpdate(dt); });
    state(
        kCredits, kLifeEnd, [this](f32) { creditsEnter(); }, [this](f32) { creditsExit(); },
        [this](f32 dt) { creditsUpdate(dt); });
    state(kRoundEnd, kInSession, {}, {}, {});   // [I] 0x1019E500 / 0x1019E4B0
    m.transitionAdd(kRoundEnd, kFrontEndLoad, 0x14);
    state(
        kFrontEndLoad, kRoot, [this](f32) { frontEndLoadEnter(); }, [this](f32) { frontEndLoadExit(); },
        [this](f32) { frontEndLoadUpdate(); });
    m.transitionAdd(kFrontEndLoad, kMainMenu, 7);
    state(kStepOut, kRoot, {}, {}, {});

    // The fields (+0x84 0, +0xD4 0, +0xD8 0; +0xCC the main menu, 0x101A16C0: [I] not made here;
    // +0x88 4, +0xFC..+0x114: [I] not read here)
    flags_ = 0;
    priority_ = 0;
    loadFlagD8_ = loadFlagD9_ = false;
    mapType_ = 4;
    // (vt+0x90 of ai::EngineInterface at the end: [I] not mirrored)
}

void GameFlow::init() {
    // 0x101A0870
    flags_ = 0;
    displayDirty_ = displayDirty_ || display1C_;
    display15_ = display16_ = display17_ = display1C_ = false;
    mapId_ = 0;           // +0xA8 (the EnumRef cleared: 0x1001D840 on +0xBC's, [I] the map's)
    stateToLoad_ = 0;     // +0xB0
    rebirthMapId_ = 0;
    rebirthStates_ = {};
    deathTriggers_.clear();
    machine_.reset();     // 0x100143D0: the machine stopped (the exits to state 2) ...
    machine_.start();     // ... and started (0x10014660)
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

namespace {
// The menus' bank's file 7 (the player manager's m_LocalizationMenuBank, 0x10006150 -> 0x1004EF70 ->
// 0x10010D10): 0x33 the loading text, 0x2B the saving text, 0x2A the debug pages'
std::string menuBankText(i32 rank) {
    const PlayerManager* pm = PlayerManager::instance();
    const u32 bank = pm ? pm->localizationMenuBank() : 0;
    return StringStruct::textOf(bank && g_ai_EngineInterface ? g_ai_EngineInterface->objectGet(bank) : nullptr, 7, rank,
                                0);
}
}  // namespace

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
        const Universe* u = Universe::instance();
        if (u && u->minimumSavingDisplayDuration() <= displayTimer_) displayTimer_ = -1.0f;
        if (displayTimer_ == -1.0f) {
            if (display1C_) {
                mainMenu_.loadingScreenShow(false, menuBankText(0x2A));  // the debug pages (0x101A1450)
            } else if ((display18_ || display19_) && !paused) {
                mainMenu_.loadingScreenShow(display20_, menuBankText(0x33));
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
        mainMenu_.savingScreenShow(paused, menuBankText(0x2B));
        display1B_ = true;
    }

    displayDirty_ = displayTimer_ != -1.0f || shown;
}

void GameFlow::directStartCheck() {
    // 0x1019CAC0
    if (flags_ & kFlagLoading) return;
    if (Universe* u = Universe::instance()) u->loading().loadedTake();  // 0x101B1E50
    const bool d9 = loadFlagD9_;
    loadFlagD9_ = false;
    loadFlagD8_ = !d9;
    if (machine_.currentIs(kDirectStart)) dispatch(0x17);
    dispatch(0x16);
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
        const PlayerManager* pm = PlayerManager::instance();
        StringStruct s;
        s.owner = pm ? pm->localizationMenuBank() : 0;
        s.txtRank = 7;
        s.txdRank = 0x25;
        s.subRank = 0;
        const std::string text = s.text();
        const char* argv[3] = {on ? "1" : "0", on ? "4" : "10", text.c_str()};
        g_FIRe_FIRe_Interface->eventCall(9, "DisplaySkipButtonEvent", 3, argv);
    }

    FlowEvent e{FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "loading: the skip button %s", on ? "shown" : "hidden");
    flowLogAdd(e);
}

bool padsJustPressed(u32 mask) {
    // 0x101A13A0: each pad that exists and is in use (io::Interface vt+0x2C, +0x64), its just-pressed
    // test (+0xA4) with the mask
    if (!g_io_Interface) return false;
    for (i32 pad = 0; pad < 4; pad++)
        if (g_io_Interface->padExists(pad) && g_io_Interface->padInUse(pad) &&
            g_io_Interface->padJustPressed(pad, mask))
            return true;

    return false;
}

namespace {
// The press that ends the loading screen: a pad's button 2 just pressed (0x101A13A0(2)), or the
// keyboard table's slots 0, 0x65 and 0x63 (0x100015C0: Escape, Enter, the slot 0x63 key)
bool skipPressed() {
    return padsJustPressed(2) || slotKeyJustPressed(0, false) || slotKeyJustPressed(0x65, false) ||
           slotKeyJustPressed(0x63, false);
}
}  // namespace

void GameFlow::levelChange(u32 state, i32 mapId, i32 mode, bool postIt) {
    // 0x101A0C00
    mode_ = mode;                             // +0xDC
    loadFlagD8_ = loadFlagD9_ = false;        // +0xD8, +0xD9
    stateToLoad_ = state;                     // +0xB0
    mapId_ = mapId;                           // +0xA8 (the EnumRef copied, 0x102FE270)
    FlowEvent e{FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "level change: %08X, map %d, mode %d", state, mapId, mode);
    flowLogAdd(e);
    if (postIt)
        post(9);
    else
        dispatch(9);

    // 0x10298CC0: the dialogues ended, their subtitles, voice and cinematic line
    if (DialogManager* dialogs = DialogManager::instance()) dialogs->cineEnd();
}

bool GameFlow::loadingCineGuard() const {
    // 0x1019D0D0: the game manager with a loading cinematic (m_EllipseList, GM+0xE8), a load of mode 3,
    // 4 or 5 (or past 7: the table's bytes at 0x1019D148), and player 0 alive (0x102DBCF0(0), its
    // player's 0x1019A350: the actor's health above 0) or no such player
    const GameManager* gm = GameManager::instance();
    if (!gm || gm->ellipseList().empty()) return false;
    if (mode_ >= 0 && mode_ <= 7 && !(mode_ >= 3 && mode_ <= 5)) return false;
    const PlayerManager* pm = PlayerManager::instance();
    const Player* p = pm ? pm->player(0) : nullptr;
    if (!p) return true;

    return p->actor && p->actor->alive();
}

void GameFlow::loadingCineAction() {
    // 0x1019D830: one of the game manager's loading cinematics, at random past the first when it has
    // more than one (the generator's step % (count - 1)); its object's AI modifier's instance (OBJ_MDFGet
    // 0x45 rank 0, ai::EngineInterface vt+0x2C) into +0xC
    const GameManager* gm = GameManager::instance();
    const std::vector<u32>& list = gm->ellipseList();
    const size_t index = list.size() > 1 ? size_t(i32(g_zd_Random.step()) % i32(list.size() - 1)) : 0;

    cine_ = {};
    cine_.object = list[index] ? g_ai_EngineInterface->levelObjectGet(list[index]) : nullptr;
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
    const Universe* u = Universe::instance();

    return !(u && u->saves().newCharacter());
}

void GameFlow::frontEndCineAction() {
    // 0x1019D8D0: the menu's +0xEC is 1 after a new game, 0 after
    // continue. Universe+0x50 is m_IntroCine, +0x54 m_LoadingCine.
    const Universe* u = Universe::instance();
    const u32 key = u ? (mainMenu_.newGame() ? u->introCine() : u->loadingCine()) : 0;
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
        views->flags |= 1;
        views->layout();
    }

    firePlayersSet(0x240);
}

void GameFlow::loadingCineExit() {
    // 0x1019D7F0: restore the player camera layout and hide the skip button.
    cine_ = {};
    if (ViewportManager* views = ViewportManager::instance()) {
        views->flags &= ~1u;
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
    bool done = false;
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
            done = true;
        }
    }

    if ((cine_.instance && cine_.instance->over()) || done) post(0x19);
}

bool GameFlow::loadingCineIs(const ActivatorEvent* event) const { return event && cine_.instance == event; }

// The game flow's FIRe players (docs/formats/fire.md 7): which of FIRe's ten movie players run and
// draw, as the states switch them.
void GameFlow::firePlayersOff() {
    // 0x1019F8E0, from the direct start's enter (0x1019CF30): every one of FIRe's ten players
    // stopped (its movie's flag 4, vt+0x30), inactive (vt+0x20), flag 0x80 set (vt+0x1C), not drawn
    // (vt+0x28), its movie's flag 2 cleared (vt+0x3C); the mask of those on (+0x2C) cleared
    if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface) {
        for (u32 i = 0; i < 10; i++) {
            fire->movieRunSet(i, false);      // vt+0x30
            fire->playerActiveSet(i, false);  // vt+0x20
            fire->playerFlag80Set(i, true);   // vt+0x1C
            fire->playerDrawnSet(i, false);   // vt+0x28
            fire->movieFlag2Set(i, false);    // vt+0x3C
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
    mask &= (flags_ & kFlagMultiplayer) ? 0x3D1u : 0x3F6u;
    if (firePlayers_ == mask) return;
    firePlayers_ = mask;
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    for (u32 i = 0; i < 10; i++) {
        const bool on = (mask >> i) & 1;
        if (fire) fire->playerDrawnSet(i, on);  // vt+0x28
        if (on) {
            firePlayersOffPending_ = false;
            if (fire) {
                fire->movieRunSet(i, true);      // vt+0x30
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
    if (firePlayersOffFrames_ > 2)
        if (FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface)
            for (u32 i = 0; i < 10; i++) {
                const bool on = (firePlayers_ >> i) & 1;
                fire->movieRunSet(i, on);
                fire->playerActiveSet(i, on);
            }
    firePlayersOffFrames_++;
}

}  // namespace Rabbids
