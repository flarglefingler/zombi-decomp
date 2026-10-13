#include "rabbids/flow/game_flow.h"

#include "rabbids/flow/flow_log.h"
#include "rabbids/flow/loading_manager.h"
#include "rabbids/flow/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/interfaces.h"

namespace rabbids {

zd_GameFlow* zd_GameFlow::instance() {
    Universe* u = Universe::instance();
    return u ? &u->gameFlow() : nullptr;
}

zd_GameFlow::zd_GameFlow() {
    // 0x1019B040: the states (0x10013D80: id, parent, enter, exit, update) and transitions
    // (0x10013F00: from, to, event, action, guard), in the constructor's order; a parent's first child
    // is its default. [I] marks a handler that isn't mirrored (its state does nothing here).
    zd_StateMachine& m = machine_;
    auto logEnter = [this](i32 s) { zd_FlowLogAdd({zd_FlowEvent::kEnter, s, machine_.event()}); };
    auto logExit = [this](i32 s) { zd_FlowLogAdd({zd_FlowEvent::kExit, s, machine_.event()}); };
    auto state = [&](i32 id, i32 parent, zd_StateMachine::Delegate enter, zd_StateMachine::Delegate exit,
                     zd_StateMachine::Delegate update) {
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
    state(kOutgame, kRoot, [this](f32) { flags_ |= kFlagOutgame; },  // 0x1019E540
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
    state(kOutgameLoad, kBootScreens,
          [](f32) {
              // 0x1019D6B0: clear the session-kit list, then request the
              // universe's m_OutgameWog with mode 1 and WOR_Reinit on commit.
              if (Universe* u = Universe::instance()) {
                  u->loading().kitsSet({});
                  u->loading().request(u->loading().outgameWog(), 1, false);
              }
          }, {},
          [](f32) {
              // 0x1019D6A0 -> 0x1019F950: only leave after the state is
              // loaded and the save manager's request machine is idle.
              if (Universe* u = Universe::instance())
                  if (u->loading().isLoaded(u->loading().outgameWog()) && !u->saves().busy())
                      u->gameFlow().post(7);
          });
    m.transitionAdd(kOutgameLoad, kUserWait, 7);
    state(kUserWait, kBootScreens,
          [this](f32) {
              // 0x1019D2F0: all ten FIRe players off; SaveManager event 6
              // (the save machine's state handler is still being mirrored).
              firePlayersOff();
          }, {},
          [this](f32) {
              // 0x1019D2B0: the EXE's bootEnvironment vt+0x38 (0xB95950)
              // AND SaveManager busy (0x101BD0E0). Only while both are true
              // does this state continue waiting.
              const bool ready = !g_bootEnvironment_Interface || g_bootEnvironment_Interface->zd_SequenceReady();
              Universe* u = Universe::instance();
              const bool busy = u && u->saves().busy();
              if (!(ready && busy)) post(0x19);
          });
    m.transitionAdd(kUserWait, kMainMenu, 0x19, [] { return false; });  // [I] the guard 0x1019F660 (0x101BD090)
    m.transitionAdd(kUserWait, kStartScreen, 0x19);
    state(kStartScreen, kBootScreens, [this](f32) { startScreenEnter(); },
          [this](f32) { startScreenExit(); }, [this](f32) { startScreenUpdate(); });
    m.transitionAdd(kStartScreen, kMainMenu, 0x19);
    state(kMainMenu, kOutgame,
          [this](f32) { mainMenu_.enter(); },
          [this](f32) { mainMenu_.exit(); },
          [this](f32 dt) {
              mainMenu_.update(dt);
              // 0x1019E0E0: the child menu's ready state (0x1E), then the
              // save manager's idle operation machine, commits the selected
              // WOG and new/continue mode before event 9.
              if (!mainMenu_.ready()) return;
              Universe* u = Universe::instance();
              if (u && u->saves().busy()) return;
              mode_ = mainMenu_.newGame() ? 0 : (u && u->saves().newCharacter() ? 2 : 1);
              stateToLoad_ = mainMenu_.stateToLoad();
              loadFlagD8_ = loadFlagD9_ = false;
              // The menu's ready-state entry at 0x101AC6CC calls 0x1019CDE0.
              // Without that player, 0x1019E370 has no slot to spawn and
              // 0x1019E2A0 never leaves the set-up state.
              playersMake();
              post(9);
          });
    // 0x1019B040: the single-player menu enters the loading child under
    // its cinematic, selecting the universe's intro or loading event first.
    m.transitionAdd(kMainMenu, kLoadingCine, 9, {}, [this](f32) { frontEndCineAction(); });
    m.transitionAdd(kMainMenu, kOverlay, 0x12);
    state(kSessionSetUp, kRoot, [this](f32) { sessionSetUpEnter(); }, [this](f32) { sessionSetUpExit(); }, {});
    m.transitionAdd(kSessionSetUp, kOutgameLoad, 0x18);
    state(kLoading, kSessionSetUp, [this](f32) { loadingEnter(); }, [this](f32) { loadingExit(); },
          [this](f32) { loadingUpdate(); });
    m.transitionAdd(kLoading, kSetUp, 0xA);
    state(kLoadingEnd, kLoading, [this](f32) { loadingEndEnter(); }, [this](f32) { loadingEndExit(); },
          [this](f32) { loadingEndUpdate(); });
    state(kLoadingCine, kLoading, [this](f32) { loadingCineEnter(); }, [this](f32) { loadingCineExit(); },
          [this](f32) { loadingCineUpdate(); });
    m.transitionAdd(kLoadingCine, kLoadingEnd, 0x19);
    state(kSetUp, kSessionSetUp, [this](f32) { setUpEnter(); }, [this](f32) { setUpExit(); },
          [this](f32 dt) { setUpUpdate(dt); });
    m.transitionAdd(kSetUp, kStart, 0xB);
    state(kDirectStart, kSessionSetUp, [this](f32) { directStartEnter(); }, {}, [this](f32) { directStartUpdate(); });
    m.transitionAdd(kDirectStart, kLoading, 9);
    state(kInSession, kRoot, [this](f32) { inSessionEnter(); }, [this](f32) { inSessionExit(); }, {});
    m.transitionAdd(kInSession, kLoadingCine, 9, [this] { return loadingCineGuard(); }, [this](f32) { loadingCineAction(); });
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
    state(kPause, kInSession, [this](f32) { pauseEnter(); },
          [this](f32) { pauseExit(); }, [this](f32 dt) { pauseUpdate(dt); });
    m.transitionAdd(kPause, kPlay, 0x13);
    m.transitionAdd(kPause, kFrontEndLoad, 0x14);
    m.transitionAdd(kPause, kBackpackPause, 0xE);
    m.transitionAdd(kPause, kOverlay, 0x12);
    state(kBackpackPause, kInSession, {}, {}, {});  // [I] 0x1019D010 / 0x1019D060 / 0x1019CFE0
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
    state(kLifeEnd, kInSession, {}, {}, {});  // [I] the exit 0x1019E860
    m.transitionAdd(kLifeEnd, kFrontEndLoad, 0x14);
    m.transitionAdd(kLifeEnd, kRoundEnd, 0x1A);
    state(kDeathScreen, kLifeEnd, [this](f32) { deathEnter(); }, [this](f32) { deathExit(); },
          [this](f32 dt) { deathUpdate(dt); });
    state(kCredits, kLifeEnd, {}, {}, {});      // [I] 0x1019E6B0 / 0x1019E7F0 / 0x1019E560 (package 13)
    state(kRoundEnd, kInSession, {}, {}, {});   // [I] 0x1019E500 / 0x1019E4B0
    m.transitionAdd(kRoundEnd, kFrontEndLoad, 0x14);
    state(kFrontEndLoad, kRoot, [this](f32) { frontEndLoadEnter(); },
          [this](f32) { frontEndLoadExit(); }, [this](f32) { frontEndLoadUpdate(); });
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

void zd_GameFlow::init() {
    // 0x101A0870
    flags_ = 0;
    displayDirty_ = displayDirty_ || display1C_;
    display15_ = display16_ = display17_ = display1C_ = false;
    mapId_ = 0;           // +0xA8 (the EnumRef cleared: 0x1001D840 on +0xBC's, [I] the map's)
    stateToLoad_ = 0;     // +0xB0
    rebirthState_ = 0;    // +0xB4
    machine_.reset();     // 0x100143D0: the machine stopped (the exits to state 2) ...
    machine_.start();     // ... and started (0x10014660)
    // (0x101FFEF0: nothing; +0xF4, +0xFC..+0x10C, +0x120: [I] not read here)
}

void zd_GameFlow::update(f32 dt) {
    // 0x101A0D00: (the universe's +0x1122 debug text, not mirrored) the clock, the machine's tick
    clock_ += dt;
    machine_.tick(dt);
    firePlayersStep();  // (+0x35, +0x38)
    // (the loading and saving texts on the main menu's movie (+0x15..+0x24, +0xCC: the menu isn't
    // made here) and the online overlay's check 0x101A10E0: [I] not mirrored)
}

void zd_GameFlow::directStartCheck() {
    // 0x1019CAC0
    if (flags_ & kFlagLoading) return;
    if (Universe* u = Universe::instance()) u->loading().loadedTake();  // 0x101B1E50
    const bool d9 = loadFlagD9_;
    loadFlagD9_ = false;
    loadFlagD8_ = !d9;
    if (machine_.currentIs(kDirectStart)) dispatch(0x17);
    dispatch(0x16);
}

void zd_GameFlow::dispatch(i32 event) {
    zd_FlowLogAdd({zd_FlowEvent::kEvent, event, 1});
    machine_.dispatch(event);
}

void zd_GameFlow::post(i32 event) {
    zd_FlowLogAdd({zd_FlowEvent::kEvent, event, 0});
    machine_.post(event);
}

}  // namespace rabbids
