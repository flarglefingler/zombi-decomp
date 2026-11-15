// rabbids' PC menus (GF+0xCC): the machine, the start screen, the top menu, the pause list and the
// menu music. The options pages are main_menu_options.cpp, the save slots main_menu_slots.cpp.

#include "rabbids/flow/main_menu/main_menu.h"

#include <cstdio>

#include "rabbids/class_registration.h"
#include "rabbids/flow/flow_log.h"
#include "rabbids/flow/game_flow.h"
#include "rabbids/flow/main_menu/menu_input.h"
#include "rabbids/flow/main_menu/menu_list.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/managers/viewport_manager.h"
#include "rabbids/managers/outgame_manager.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/scripts/activator_event.h"
#include "rabbids/string_struct.h"

namespace rabbids {

namespace {
constexpr f32 kTransition = 0.7f;  // 0x3F333333: a page's selection transition

bool inSession() {
    Universe* u = Universe::instance();
    return u && (u->gameFlow().flags() & 1u);
}
}  // namespace

MainMenu::MainMenu() {
    // 0x101A16C0: the states and transitions in its order (a parent's first child its default)
    zd_StateMachine& m = machine_;
    using D = zd_StateMachine::Delegate;
    const auto h = [this](void (MainMenu::*f)()) -> D { return [this, f](f32) { (this->*f)(); }; };
    m.stateAdd(kRoot, -1);
    m.stateAdd(kStartScreen, kRoot, h(&MainMenu::startScreenEnter), h(&MainMenu::startScreenExit),
               h(&MainMenu::startScreenUpdate));
    m.transitionAdd(kStartScreen, kProfileWait, 6);
    m.transitionAdd(kStartScreen, kAttract, 0x1D);
    m.stateAdd(kProfileWait, kRoot, h(&MainMenu::profileWaitEnter), h(&MainMenu::profileWaitExit),
               h(&MainMenu::profileWaitUpdate));
    m.transitionAdd(kProfileWait, kTop, 6);
    m.stateAdd(kPause, kRoot, h(&MainMenu::pauseEnter), h(&MainMenu::pauseExit), h(&MainMenu::pauseUpdate));
    m.transitionAdd(kPause, kOptions, 0xA);
    m.transitionAdd(kRoot, kPause, 0x18);

    // [I] 0x101AF790, the multiplayer's (not reached in single player)
    m.stateAdd(kMultiplayer, kRoot);
    m.transitionAdd(kMultiplayer, kStartScreen, 0x1E);
    m.transitionAdd(kRoot, kMultiplayer, 0x1A);
    m.stateAdd(kTop, kRoot, h(&MainMenu::topEnter), h(&MainMenu::topExit), h(&MainMenu::topUpdate));
    m.transitionAdd(kTop, kMapLauncher, 0xD);
    m.transitionAdd(kTop, kOptions, 0xA);
    m.transitionAdd(kTop, kDebug, 0xB);
    m.transitionAdd(kTop, kSlotsRoot, 6);
    m.transitionAdd(kTop, kStartScreen, 7);
    m.stateAdd(kSlotsRoot, kRoot, h(&MainMenu::slotsRootEnter), [](f32) { zd_MenuListsHide(); });  // 0x101ACC20
    m.stateAdd(kSlotsRefresh, kSlotsRoot, h(&MainMenu::slotsRefreshEnter), {}, h(&MainMenu::slotsRefreshUpdate));
    m.transitionAdd(kSlotsRefresh, kSlots, 6);
    m.stateAdd(kSlots, kSlotsRoot, h(&MainMenu::slotsEnter), {}, h(&MainMenu::slotsUpdate));
    m.transitionAdd(kSlots, kTop, 7);
    m.transitionAdd(kSlots, kReadyRoot, 6);
    m.transitionAdd(kSlots, kContinueLoad, 8);
    m.transitionAdd(kSlots, kSlotErase, 9);
    m.stateAdd(kContinueLoad, kSlotsRoot, {}, {}, h(&MainMenu::continueLoadUpdate));
    m.transitionAdd(kContinueLoad, kSlotsRefresh, 7);
    m.transitionAdd(kContinueLoad, kReadyRoot, 6);
    m.stateAdd(kSlotErase, kSlotsRoot, {}, {}, h(&MainMenu::slotEraseUpdate));
    m.transitionAdd(kSlotErase, kSlotsRefresh, 7);
    m.transitionAdd(kSlotErase, kSlotsRefresh, 6);

    // 0x101ACAA0 / 0x101ACC20 / 0x101AC930: the developer's level list (the top menu's action 4 with the
    // universe's +0x113A debug flag, off in retail; ZD_MAP_LAUNCHER)
    m.stateAdd(
        kMapLauncher, kRoot, h(&MainMenu::mapLauncherEnter), [](f32) { zd_MenuListsHide(); },
        h(&MainMenu::mapLauncherUpdate));
    m.transitionAdd(kMapLauncher, kTop, 7);
    m.transitionAdd(kMapLauncher, kReadyRoot, 6);
    m.stateAdd(kReadyRoot, kRoot);
    m.stateAdd(kReady, kReadyRoot, h(&MainMenu::readyEnter));

    // [I] 0x101AB7B0... the developer pages (no retail path posts 0xB)
    m.stateAdd(kDebug, kRoot);
    m.transitionAdd(kDebug, kTop, 7);
    m.stateAdd(kDebugList, kDebug);
    m.transitionAdd(kDebugList, kDebugPage, 6);
    m.transitionAdd(kDebugList, kTop, 6);
    m.stateAdd(kDebugPage, kDebug);

    // 0x101AAA90
    m.stateAdd(kOptionsRoot, kRoot, h(&MainMenu::optionsRootEnter), [this](f32) { optionsSnapshot_.clear(); });
    m.stateAdd(kOptions, kOptionsRoot, h(&MainMenu::optionsEnter), {}, h(&MainMenu::optionsUpdate));

    // 0x101A6CA0 / 0x101A6CC0: back to the pause in session, else to the top menu
    m.transitionAdd(kOptions, kPause, 7, [] { return inSession(); });
    m.transitionAdd(kOptions, kTop, 7, [] { return !inSession(); });
    m.transitionAdd(kOptions, kController, 0xF);
    m.transitionAdd(kOptions, kControls, 0x10);
    m.transitionAdd(kOptions, kKeyboardMouse, 0x11);
    m.transitionAdd(kOptions, kDisplay, 0x13);
    m.transitionAdd(kOptions, kSound, 0x14);
    m.transitionAdd(kOptions, kLanguage, 0x15);
    m.transitionAdd(kOptions, kCredits, 0x16);
    m.transitionAdd(kOptions, kRewards, 0x17);
    m.stateAdd(kController, kOptionsRoot, h(&MainMenu::controllerEnter), h(&MainMenu::controlsExit),
               h(&MainMenu::controllerUpdate));
    m.transitionAdd(kController, kOptions, 7);
    m.stateAdd(kControls, kOptionsRoot, h(&MainMenu::controlsEnter), h(&MainMenu::controlsExit),
               h(&MainMenu::controlsUpdate));

    m.transitionAdd(kControls, kOptions, 7);
    m.stateAdd(kKeyboardMouse, kOptionsRoot, h(&MainMenu::keyboardMouseEnter), {}, h(&MainMenu::keyboardMouseUpdate));
    m.transitionAdd(kKeyboardMouse, kOptions, 7);
    m.transitionAdd(kKeyboardMouse, kRemap, 0x12);
    m.stateAdd(kRemap, kOptionsRoot, h(&MainMenu::remapEnter), h(&MainMenu::remapExit), h(&MainMenu::remapUpdate));
    m.transitionAdd(kRemap, kKeyboardMouse, 7);
    m.stateAdd(kDisplay, kOptionsRoot, h(&MainMenu::displayEnter), h(&MainMenu::displayExit),
               h(&MainMenu::displayUpdate));
    m.transitionAdd(kDisplay, kOptions, 7);
    m.stateAdd(kSound, kOptionsRoot, h(&MainMenu::soundEnter), h(&MainMenu::soundExit), h(&MainMenu::soundUpdate));
    m.transitionAdd(kSound, kOptions, 7);
    m.stateAdd(kLanguage, kOptionsRoot, h(&MainMenu::languageEnter), {}, h(&MainMenu::languageUpdate));
    m.transitionAdd(kLanguage, kOptions, 7);
    m.stateAdd(kCredits, kOptionsRoot, h(&MainMenu::creditsEnter), h(&MainMenu::creditsExit),
               h(&MainMenu::creditsUpdate));
    m.transitionAdd(kCredits, kOptions, 7);
    m.stateAdd(kRewards, kOptionsRoot, h(&MainMenu::rewardsEnter), {}, h(&MainMenu::rewardsUpdate));
    m.transitionAdd(kRewards, kOptions, 7);

    // 0x101A7800 / 0x101A7890 / 0x101A7690: the start screen's idle movie (event 0x1D after 30 s,
    // docs/gameplay/flow/front_end.md); any input or its end posts 0x1E, back to the start screen
    m.stateAdd(kAttract, kRoot, h(&MainMenu::attractEnter), h(&MainMenu::attractExit), h(&MainMenu::attractUpdate));
    m.transitionAdd(kAttract, kStartScreen, 0x1E);

    // 0x101A38E0: the overlays' machine, started now. [I] Its screens (7: a lost pad's, 0x101AA5B0;
    // 8: 0x101AA9A0; 9: 0x101AA790) aren't mirrored: only a lost pad's event 0x19 reaches it
    // (overlayUpdate), with the menu's pad index (+0xC8), which stays -1 here (0x101AEB30)
    zd_StateMachine& o = overlay_;
    o.stateAdd(4, -1);
    o.stateAdd(5, 4);
    o.stateAdd(6, 4);
    o.stateAdd(8, 6);
    o.transitionAdd(8, 5, 6);
    o.transitionAdd(5, 8, 0x1A);
    o.stateAdd(7, 6);
    o.transitionAdd(7, 5, 6);
    o.transitionAdd(5, 7, 0x19);
    o.transitionAdd(7, 8, 0x1A);
    o.stateAdd(9, 6);
    o.transitionAdd(9, 5, 6);
    o.transitionAdd(5, 9, 0x1B);
    o.transitionAdd(9, 8, 0x1A);
    o.transitionAdd(9, 7, 0x19);
    o.start();
}

void MainMenu::reset(bool start) {
    // 0x101AFF50
    selection_ = 0;
    optionsSelection_ = pauseSelection_ = topSelection_ = 0;

    // The views manager's +0x8C: 4 cleared, 2 set (as DRCApplication::ready does), then its layout
    // (0x102DF440)
    if (ViewportManager* views = ViewportManager::instance()) {
        views->flags = (views->flags & ~4u) | 2u;
        views->layout();
    }

    stateToLoad_ = 0;  // DAT_1037B2E8, the null state
    mapToLoad_ = 0;
    developerList_ = false;  // +0xB4
    if (zd_GameFlow* flow = zd_GameFlow::instance()) {
        const GameManager* gm = GameManager::instance();
        flow->firePlayersSet(gm && !gm->zd_HudGaugesShown() ? 0x240u : 0x180u);  // 0x101A0990
    }

    // (io::Interface vt+0x18 / +0x20 and the menu's controller, 0x102D90A0: [I] T122)
    resetting_ = !firstReset_;
    machine_.reset();
    if (start) machine_.start();
    if (!firstReset_)
        machine_.dispatch(6);
    else
        firstReset_ = false;
    resetting_ = false;

    // (the two movies' player objects, +0x214 / +0x218 vt+0x14: [I] not mirrored, FIRe's players are
    // the game flow's mask)
    zd_MenuEvent(8, "displaySoloMultiScrollbarEvent", {"0"});
    zd_MenuEvent(7, "displaySoloMultiScrollbarDRCEvent", {"0"});
    // (DAT_1037B2F4's once: the boot environment's and platform player's texts: not mirrored)
}

void MainMenu::close() {
    // 0x101A6B30: (the movies' player objects hidden, the views manager's bit 0: not mirrored) the
    // machine stopped (its states' exits), the transition dropped
    machine_.reset();
    transitionTime_ = 0;
}

void MainMenu::hideEverything() {
    // 0x101A6A40
    zd_MenuEvent(8, "displaySoloMultiScrollbarEvent", {"0"});
    zd_MenuEvent(7, "displaySoloMultiScrollbarDRCEvent", {"0"});
    zd_MenuEvent(8, "hideEverythingEvent", {""});
    zd_MenuEvent(7, "hideEverythingEvent", {""});
    popupShown_ = false;
}

void MainMenu::sessionExit() {
    // 0x101B0160 (the controller deleted: T122)
    close();
    musicSet(false);
}

void MainMenu::update(f32 dt) {
    // 0x101B0230 (the controller's vt+0x9C: T122), after the base update's first step, 0x101990B0
    // (0x10197FE0): the platform to the movies when it changed
    if (PlayerManager* pm = PlayerManager::instance()) pm->initializeEventSend();
    dt_ = dt;
    timer_ += dt;
    if (transitionTime_ <= 0.0f) {
        machine_.tick(dt);
    } else {
        transitionTime_ -= dt;
        if (transitionTime_ <= 0.0f) {
            machine_.post(transitionEvent_);
            transitionEvent_ = -1;
        }
    }
    // (0x101B0540, a signed-out user's removal; the two movies' visibility: not mirrored)
}

void MainMenu::overlayUpdate(f32 dt) {
    // 0x101B0190
    if (transitionTime_ > 0.0f) return;

    // (the game manager's gate 0x10288D00: docs/deviations.md T117)
    // (the menu's pad, +0xC8, is -1 here: no lost pad's 0x19)
    overlayClock_ += dt;
    overlay_.tick(dt);
}

void MainMenu::pauseReset() {
    // 0x101A46A0 -> 0x101A4700: the saved selections, the machine started again (the controller: T122;
    // the movies' players: not mirrored), then event 0x18 (-> 0x1F) and the empty value strips
    optionsSelection_ = pauseSelection_ = topSelection_ = 0;
    machine_.reset();
    machine_.start();
    machine_.dispatch(0x18);
    zd_MenuEvent(8, "displaySoloMultiScrollbarEvent", {"0"});
    zd_MenuEvent(7, "displaySoloMultiScrollbarDRCEvent", {"0"});
}

void MainMenu::transitionQueue(i32 event, f32 seconds, i32 selection) {
    transitionEvent_ = event;
    transitionTime_ = seconds;
    zd_MenuTransitionShow(selection);  // 0x101AFAD0
}

void MainMenu::musicSet(bool on) {
    // 0x101AF840: SND_Mus_StartScreen($91D).obj (8B0108E4, in _kit_fixe), its sound kit (MDF 0x16).
    // On: unless its instance (+0xA4) still plays, item 0 (item 1 with the online skin, 0x102DC9D0(0),
    // never here) played following that object, flags 0. Off: the instance stopped, then whatever of
    // items 0 and 1 still follows the object (SND_Stop)
    if (!g_AIFunctionTable || !g_ai_EngineInterface) return;
    zd_OBJ* source = g_ai_EngineInterface->zd_LevelObjectGet(0x8B0108E4);
    zd_MDF* kit = source ? g_AIFunctionTable->OBJ_MDFGet(source, 0x16, 0) : nullptr;
    if (!kit) return;
    if (on) {
        if (musicInstance_ != -1 && g_AIFunctionTable->SND_InstanceIsPlaying(musicInstance_)) return;
        musicInstance_ = g_AIFunctionTable->SND_Play(kit, 0, source, 0);
        return;
    }

    if (musicInstance_ != -1) g_AIFunctionTable->SND_InstanceStop(musicInstance_);
    musicInstance_ = -1;
    g_AIFunctionTable->SND_Stop(kit, 0, source, 0);
    g_AIFunctionTable->SND_Stop(kit, 1, source, 0);
}

// --- The start screen (5) and the profile's wait (0x16) ---

void MainMenu::startScreenEnter() {
    // 0x101AEB30: not in session (the pause's reset passes through it)
    if (inSession()) return;
    timer_ = 0;
    topEntered_ = false;
    idle_ = 0;
    attract_ = false;

    // Every world's render-parameter blocks (class 0x28) of ID 10, FadeBlack, switched off
    // (WOR_CountGet / WOR_MDFGetByIndex). (The profile interface's: not mirrored.)
    // Unless the reset runs it (+0x255) the menu's pad (+0xC8) is -1 (io vt+0x60(1), the controller: T122)
    if (g_AIFunctionTable) {
        const ai::AIFunctionTable& ai = *g_AIFunctionTable;
        for (i64 w = 0; w < ai.WOR_CountGet(); ++w)
            for (i64 i = 0; zd_MDF* m = ai.WOR_MDFGetByIndex(w, 0x28, i); ++i)
                if (ai.MDF_IDGet(m) == 10) ai.MDF_ControlApplySet(m, 0);
    }

    // 0x101990B0 (the menu controller's): the movies' glyph set, sent before the prompt shows, so
    // that a pad connected and untouched has "Press <8>" drawn as the pad's button
    if (PlayerManager* pm = PlayerManager::instance()) pm->initializeEventSend();

    // The prompt: the menu bank's rank 0x9D ("Press <8> to start"; '<' becomes '4' when the pad's
    // buttons are swapped, never on PC)
    const std::string prompt = zd_MenuText(0x9D);
    zd_MenuEvent(8, "displayStartScreenEvent", {"1", "0", prompt.c_str()});
    zd_MenuEvent(7, "displayStartScreenEvent", {"1", "0", prompt.c_str()});
    if (g_AIFunctionTable) g_AIFunctionTable->SND_InstanceParamSet(0, 0xA9, 0.0f);  // slib::ai vt+0x88(0, 0xA9, 0)

    // (+0xC4 = 0x80: the controller's; the first time (+0x9C) the error interface's or the tracking's
    // start: not mirrored)
    startScreenShown_ = true;
    musicSet(true);  // 0x101AF840(1)
}

void MainMenu::startScreenExit() {
    // 0x101AF180 (the controller's +0xC4: T122)
    zd_MenuEvent(8, "displayStartScreenEvent", {"0"});
    zd_MenuEvent(7, "displayStartScreenEvent", {"0"});
}

void MainMenu::startScreenUpdate() {
    // 0x101AE920: the input with no rows; Return / a click / pad Start or A start (0x101AF1F0) (the
    // menu's controller, +0xBC: its +0xC4 and its +0x33A8 bit 8, which also starts, T122). The idle
    // time (+0x238) takes this frame's dt (+0x23C) on the codes none, back, the arrows and sticks,
    // Delete and pad X (the switch's cases 0, 3..0xB, 0x10 and 0x11) while no movie runs (+0x240); at
    // 30 s the attract movie's event 0x1D is posted, every frame until the machine takes it. The
    // click codes on rows and the scroll (0xC..0xF) neither add to it nor clear it: so a pointer
    // moved over the start screen doesn't reset it (the mouse gives no code without rows, except a
    // click, which starts). The byte at +0x24D, a signed-in user's flag (0x101B0540 clears it when
    // that user goes), clears the idle time ahead of the read; nothing in the menu's code
    // (0x101A0000..0x101B1000) sets it, so it stays 0 on PC. With the memory notice up, a confirm
    // or back closes it and goes on
    const i32 code = zd_MenuInputRead(&selection_, 0, &timer_, false, 0xFFFF);

    if (!popup_) {
        switch (code) {
            case kMenuConfirm:
            case kMenuStart:
                startPressed();
                return;
            case kMenuNone:
            case kMenuBack:
            case kMenuDown:
            case kMenuUp:
            case kMenuRight:
            case kMenuLeft:
            case kMenuStickDown:
            case kMenuStickUp:
            case kMenuStickRight:
            case kMenuStickLeft:
            case kMenuDelete:
            case kMenuPadX:
                if (!attract_) {
                    idle_ += dt_;
                    if (kAttractIdleTime <= idle_) machine_.post(0x1D);
                }

                break;
            default:
                break;
        }

        return;
    }

    if (code == kMenuConfirm || code == kMenuBack || code == kMenuClickValue || code == kMenuClickLabel) {
        zd_MenuPopupHide(false);
        popupShown_ = false;
        zd_MenuSound(3);
        zd_MenuEvent(8, "resetSoloMultiEvent", {});  // 0x101AFA20
        zd_MenuEvent(8, "displaySoloMultiScrollbarEvent", {"0"});
        zd_MenuEvent(7, "displaySoloMultiScrollbarDRCEvent", {"0"});
        machine_.post(6);
        popup_ = false;
    }
}

// --- The start screen's idle movie (6) ---

zd_OBJ* MainMenu::attractObject() const {
    // 0x101A7800 / 0x101A7890 / 0x101A7690 each ask ai::EngineInterface vt+0x18 for the object the
    // universe's m_LoadingCine (+0x54, which a continue's loading screen plays too) names, the one
    // the level state's loads made
    const Universe* u = Universe::instance();
    const u32 key = u ? u->loadingCine() : 0;

    return key && g_ai_EngineInterface ? g_ai_EngineInterface->zd_LevelObjectGet(key) : nullptr;
}

void MainMenu::attractEnter() {
    // 0x101A7800: the start screen's music off (0x101AF840(0)), the movie's flag (+0x240) set, and the
    // cinematic's object initialised again (its event back at its start), applied and not rendered
    musicSet(false);
    attract_ = true;
    zd_FlowEvent note{zd_FlowEvent::kNote};  // (tools: the flow log's note)
    std::snprintf(note.text, sizeof(note.text), "menu: the start screen's idle movie begins (idle %.2f s)", idle_);
    zd_FlowLogAdd(note);
    if (zd_OBJ* object = attractObject()) {
        object->zd_Reinit();                 // vt+0xB0
        object->zd_ControlApplySet(true);    // vt+0x6C
        object->zd_ControlRenderSet(false);  // vt+0x74
    }
}

void MainMenu::attractExit() {
    // 0x101A7890: the music back on (0x101AF840(1)), the flag cleared, the object initialised again
    // (its event stopped), applied off and not rendered
    musicSet(true);
    attract_ = false;
    zd_FlowEvent note{zd_FlowEvent::kNote};
    std::snprintf(note.text, sizeof(note.text), "menu: the start screen's idle movie ends");
    zd_FlowLogAdd(note);
    if (zd_OBJ* object = attractObject()) {
        object->zd_Reinit();
        object->zd_ControlApplySet(false);
        object->zd_ControlRenderSet(false);
    }
}

void MainMenu::attractUpdate() {
    // 0x101A7690: any pad's Start, A, B, X or Y just pressed (0x101A13A0 with 0x200, 1, 2, 4, 8) or
    // any key of the keyboard table (0x100013D0) ends it: with an object that has its event, the
    // cinematic's interface off (0x1014DCA0(0): the render-parameter block 0x1A5), then event 0x1E.
    // Without input: no object is over at once; an object that isn't applied yet (its apply bit,
    // vt+0x68, comes after the call: the object pass) is applied again and the update goes no
    // further; once applied, its event over (the instance's +0xFC) posts 0x1E
    zd_OBJ* object = attractObject();
    const PlayerManager* pm = PlayerManager::instance();
    const bool input = zd_PadsJustPressed(0x200) || zd_PadsJustPressed(1) || zd_PadsJustPressed(2) ||
                       zd_PadsJustPressed(4) || zd_PadsJustPressed(8) || (pm && pm->keySlotJustPressed() != -1);

    if (input) {
        if (object && instanceOf<ActivatorEvent>(object))
            if (zd_MDF* bars = g_AIFunctionTable->WOR_MDFGetByID(0x28, 0x1A5))
                g_AIFunctionTable->MDF_ControlApplySet(bars, 0);
    } else if (object) {
        if (!object->zd_ControlAppliedGet()) {
            object->zd_ControlApplySet(true);
            object->zd_ControlRenderSet(false);
            return;
        }

        const ActivatorEvent* event = instanceOf<ActivatorEvent>(object);
        if (!event || !event->over()) return;
    }

    machine_.post(0x1E);
}

void MainMenu::startPressed() {
    // 0x101AF1F0: cue 1; the 1 GB video card notice the first time (ai::EngineInterface vt+0x94
    // under 0x60000000 and HasEnteredMenuOnce clear: [I] the host's memory isn't asked, T124), else
    // the list reset and event 6. HasEnteredMenuOnce (universe +0x1121, the options' +0x51) set and
    // the global saved (0x101BCDE0) the first time
    zd_MenuSound(1);
    zd_MenuEvent(8, "resetSoloMultiEvent", {});
    zd_MenuEvent(8, "displaySoloMultiScrollbarEvent", {"0"});
    zd_MenuEvent(7, "displaySoloMultiScrollbarDRCEvent", {"0"});
    machine_.post(6);
    if (Universe* u = Universe::instance())
        if (!u->saves().optionBool("HasEnteredMenuOnce", false)) {
            u->saves().optionBoolSet("HasEnteredMenuOnce", true);
            u->saves().changed();
        }
}

void MainMenu::profileWaitEnter() {
    // 0x101AAC10
    timer_ = 0;
    profileTextShown_ = false;
}

void MainMenu::profileWaitExit() {
    // 0x101AAC30: the loading and saving screens hidden
    zd_MenuEvent(8, "displayLoadingScreenEvent", {"0"});
    zd_MenuEvent(9, "displaySavingScreenEvent", {"0"});
}

void MainMenu::profileWaitUpdate() {
    // 0x101AAB30: on with event 6 once the save manager has listed the slots (universe +0xFCB, its
    // +0xF27); else, after 0.5 s, the loading screen (0x101A4420 with the bank's file 7 rank 0x33)
    Universe* u = Universe::instance();
    if (u && u->saves().listed()) {
        machine_.post(6);
        return;
    }

    if (!profileTextShown_ && timer_ > 0.5f) {
        profileTextShown_ = true;
        const PlayerManager* pm = PlayerManager::instance();
        const u32 bank = pm ? pm->localizationMenuBank() : 0;
        const std::string text = StringStruct::textOf(
            bank && g_ai_EngineInterface ? g_ai_EngineInterface->zd_ObjectGet(bank) : nullptr, 7, 0x33, 0);

        loadingScreenShow(false, text);  // 0x101A4420(0, text)
    }
}

// --- The top menu (0x17) ---

void MainMenu::topEnter() {
    // 0x101AE230: (FIRe vt+0x54(8): not in the interface here) the selection -1 (the saved one shown
    // at the first update), the player's name (+0xF4, 0x10009CF0: not mirrored), parameter 0xA9 at 1
    selection_ = -1;
    timer_ = 0;
    if (g_AIFunctionTable) g_AIFunctionTable->SND_InstanceParamSet(0, 0xA9, 1.0f);
    quitPopup_ = false;
    topEntered_ = true;
}

void MainMenu::topExit() {
    // 0x101AE2B0: the lists hidden, the GamePad's info box (file 8 ranks 0x44..0x46 at 0x10336140,
    // each after "\n\n")
    zd_MenuEvent(8, "displaySoloMultiEvent", {"0"});
    zd_MenuEvent(7, "displaySoloMultiDRCEvent", {"0"});
    const PlayerManager* pm = PlayerManager::instance();
    const u32 bank = pm ? pm->localizationMenuBank() : 0;
    zd_OBJ* owner = bank && g_ai_EngineInterface ? g_ai_EngineInterface->zd_ObjectGet(bank) : nullptr;
    std::string box;

    for (i32 rank : {0x44, 0x45, 0x46}) box += "\n\n" + StringStruct::textOf(owner, 8, rank, 0);
    zd_MenuEvent(7, "displayMultiInfoTextBoxDRCEvent", {"1", box.c_str()});
}

void MainMenu::topShow() {
    // 0x101ADC40: CAMPAIGN, (Uplay when UbiServices is up: [I] no UbiServices here, T128), OPTIONS,
    // (the developer's MAP LAUNCHER with the universe's +0x113A), QUIT
    zd_MenuList list;
    list.add(1, 0, 2);
    list.add(0xB, 3, 0xC);
    if (const Universe* universe = Universe::instance(); universe && universe->mapLauncher())
        list.addText("MAP LAUNCHER", 4, "");  // 0x10006380(L"MAP LAUNCHER", 4, 0), with +0x113A
    list.add(0xB1, 6, 0xB2);
    list.show(selection_, 0, false, true);
    zd_MenuEvent(7, "displaySoloMultiDRCEvent", {"1", "0"});
    zd_MenuEvent(8, "hideMultiplayerElementsEvent", {});
    zd_MenuEvent(7, "hideMultiplayerElementsDRCEvent", {});
}

void MainMenu::quitPopupShow() {
    const std::string title = zd_MenuText(0x105), yes = zd_MenuText(0x53), no = zd_MenuText(0x54);
    zd_MenuPopupShow(title, yes, no, popupChoice_ ? 1 : 0, false);
    popupShown_ = true;
}

void MainMenu::topUpdate() {
    // 0x101ADD70
    if (selection_ == -1) {
        selection_ = topSelection_;
        topShow();
    }

    if (!quitPopup_) {
        const i32 code = zd_MenuInputRead(&selection_, zd_MenuListCount(), &timer_, false, 0xFFFF);
        i32 shown = selection_;
        switch (code) {
            case kMenuConfirm:
            case kMenuStart:
                zd_MenuSound(2);
                topSelection_ = selection_;
                switch (zd_MenuListAction(selection_)) {
                    case 0:  // CAMPAIGN: the save slots (event 6), the camera's transition 0 and cue 5
                        transitionQueue(6, kTransition, selection_);
                        if (OutgameManager* out = OutgameManager::instance())
                            if (out->transition(0)) zd_MenuSound(5);
                        return;
                    case 3:  // OPTIONS: event 0xA, transition 3 (empty on PC)
                        transitionQueue(0xA, kTransition, selection_);
                        if (OutgameManager* out = OutgameManager::instance())
                            if (out->transition(3)) zd_MenuSound(5);
                        return;
                    case 6:  // QUIT: its popup on "No" (cue 2 again)
                        zd_MenuSound(2);
                        popupRow_ = selection_;
                        popupChoice_ = true;
                        quitPopupShow();
                        quitPopup_ = true;

                        return;
                    case 4: {  // the developer's MAP LAUNCHER (0x101ADD70: only with +0x113A): event 0xD, 0.7 s
                        const Universe* universe = Universe::instance();
                        if (!universe || !universe->mapLauncher()) return;
                        transitionQueue(0xD, kTransition, selection_);
                        return;
                    }
                    default:  // (1 multiplayer, 2 Uplay: not in this list)
                        return;
                }
            case kMenuBack:  // back to the start screen (event 7)
                topSelection_ = 0;
                zd_MenuSound(3);
                transitionEvent_ = 7;
                shown = -1;

                break;
            case kMenuDown:
            case kMenuUp:
            case kMenuStickDown:
            case kMenuStickUp:
                zd_MenuSound(0);
                topShow();
                return;
            default:
                return;
        }

        transitionTime_ = kTransition;
        zd_MenuTransitionShow(shown);
        return;
    }

    // The exit popup: Yes quits (DisplayInterface vt+0x48), No or back closes it, the arrows toggle it
    const i32 code = zd_MenuInputRead(&selection_, zd_MenuListCount(), &timer_, false, 0xFFFF);
    switch (code) {
        case kMenuConfirm:
        case kMenuStart:
            zd_MenuSound(2);
            if (!popupChoice_) {
                if (g_lynutils_DisplayInterface) g_lynutils_DisplayInterface->zd_Quit();
                return;
            }

            quitPopup_ = false;
            break;
        case kMenuBack:
            zd_MenuSound(3);
            quitPopup_ = false;
            break;
        case kMenuRight:
        case kMenuLeft:
        case kMenuStickRight:
        case kMenuStickLeft:
            popupChoice_ = !popupChoice_;
            zd_MenuSound(0);
            quitPopupShow();
            return;
        default:
            return;
    }

    zd_MenuPopupHide(true);
    selection_ = popupRow_;
    popupShown_ = false;
    popupRow_ = -1;
}

// --- The pause list (0x1F) ---

void MainMenu::pauseEnter() {
    // 0x101ACF90: the saved selection, the title shown, the list sent at the next update
    selection_ = pauseSelection_;
    timer_ = 0;
    zd_MenuEvent(8, "displayTitleEvent", {"1"});
    popup_ = false;
    popupChoice_ = true;
    pauseRedisplay_ = true;
}

void MainMenu::pauseExit() {
    // 0x101ACFF0: the popup, the GamePad's pause, the list and the title hidden
    zd_MenuPopupHide(false);
    popupShown_ = false;
    zd_MenuEvent(7, "displayPauseScreenEvent", {"0"});
    zd_MenuEvent(8, "displaySoloMultiEvent", {"0"});
    zd_MenuEvent(7, "displaySoloMultiDRCEvent", {"0"});
    zd_MenuEvent(8, "displayTitleEvent", {"0"});
}

void MainMenu::pauseShow() {
    // 0x101B03E0: RESUME, OPTIONS, (Uplay with UbiServices: T128), QUIT
    zd_MenuList list;
    list.add(0x55, 5, 0x72);
    list.add(0x39, 3, 0x0C);
    list.add(0x56, 6, 0x71);
    list.show(selection_, 0, false, true);
    zd_MenuEvent(7, "displaySoloMultiDRCEvent", {"1", "1"});
    zd_MenuEvent(8, "hideMultiplayerElementsEvent", {});
    zd_MenuEvent(7, "hideMultiplayerElementsDRCEvent", {});
}

void MainMenu::pausePopupShow() {
    const std::string title = zd_MenuText(0x104), yes = zd_MenuText(0x53), no = zd_MenuText(0x54);
    zd_MenuPopupShow(title, yes, no, popupChoice_ ? 1 : 0, false);
    popupShown_ = true;
}

void MainMenu::resume() {
    // 0x101AD5F0: the saved selections dropped, the transition frame, the game flow's event 0x13
    pauseSelection_ = 0;
    optionsSelection_ = 0;
    zd_MenuTransitionShow(selection_);
    if (zd_GameFlow* flow = zd_GameFlow::instance()) flow->post(0x13);
}

void MainMenu::pauseUpdate() {
    // 0x101ACF40 -> 0x101AD630 (single player; 0x101AD0E0 is the multiplayer's), then the list sent
    // again when asked (+0x24C)
    const u32 count = popup_ ? 2 : zd_MenuListCount();
    const i32 code = zd_MenuInputRead(&selection_, count, &timer_, false, 0xFFFF);
    const auto closePopup = [this] {
        zd_MenuPopupHide(false);
        selection_ = pauseSelection_;
        popupShown_ = false;
        popup_ = false;
    };

    switch (code) {
        case kMenuStart:
            // Pad Start resumes, from the list or its popup (which it closes, whichever button is on)
            if (inSession()) {
                if (popup_) {
                    zd_MenuPopupHide(false);
                    popupShown_ = false;
                    selection_ = pauseSelection_;
                }

                zd_MenuSound(2);
                resume();
                break;
            }

            [[fallthrough]];
        case kMenuConfirm:
            zd_MenuSound(2);
            if (!popup_) {
                pauseSelection_ = selection_;
                switch (zd_MenuListAction(selection_)) {
                    case 3:  // OPTIONS
                        transitionQueue(0xA, kTransition, selection_);
                        break;
                    case 5:  // RESUME
                        resume();
                        break;
                    case 6:  // QUIT: its popup on "No"
                        popupChoice_ = true;
                        pausePopupShow();
                        popup_ = true;
                        break;
                    default:  // (2: Uplay, T128)
                        break;
                }
            } else if (!popupChoice_) {
                // Yes: back to the front end (0x101A0760)
                zd_MenuPopupHide(false);
                const i32 row = pauseSelection_;
                popupShown_ = false;
                selection_ = row;
                pauseSelection_ = 0;
                popup_ = false;
                zd_MenuTransitionShow(row);
                zd_MenuEvent(8, "displayTitleEvent", {"0"});
                if (zd_GameFlow* flow = zd_GameFlow::instance()) flow->quitToMenu();
            } else {
                closePopup();
            }

            break;
        case kMenuBack:
            if (popup_) {
                closePopup();  // (no cue)
                break;
            }

            pauseSelection_ = 0;
            zd_MenuSound(3);
            resume();
            break;
        case kMenuDown:
        case kMenuUp:
        case kMenuStickDown:
        case kMenuStickUp:
            if (!popup_) {
                zd_MenuSound(0);
                pauseRedisplay_ = true;
            }

            break;
        case kMenuRight:
        case kMenuLeft:
        case kMenuStickRight:
        case kMenuStickLeft:
            if (popup_) {
                popupChoice_ = !popupChoice_;
                zd_MenuSound(0);
                pausePopupShow();
            }

            break;
        default:
            break;
    }

    if (pauseRedisplay_) {
        pauseShow();
        pauseRedisplay_ = false;
    }
}

// --- The slots' parents (0x18, 0x19, 0x1B, 0x1C) and the ready state (0x1E) ---

void MainMenu::slotsRootEnter() {
    // 0x101ACBC0: the selection, the timer, universe +0x1064 set (the game manager's: not read here),
    // parameter 0xA9 at 2 (the save screen's layer), the save manager's 0x101BB560 (the slots' infos
    // read again: SaveManager::slotInfo reads them when asked)
    selection_ = 0;
    timer_ = 0;
    if (g_AIFunctionTable) g_AIFunctionTable->SND_InstanceParamSet(0, 0xA9, 2.0f);
}

void MainMenu::slotsRefreshEnter() {
    // 0x101ADC20: (0x101ACAD0, the slots' developer labels: not shown) the save manager's listing
    // asked (0x101BDDD0)
    if (Universe* u = Universe::instance()) u->saves().listRequest();
}

void MainMenu::slotsRefreshUpdate() {
    // 0x101ADBB0: on (event 6) once the save manager's listing is done (0x101BD1B0)
    Universe* u = Universe::instance();
    if (u && !u->saves().listing()) machine_.post(6);
}

void MainMenu::continueLoadUpdate() {
    // 0x101AC6E0: once the profile is read (0x101BD160), a profile (0x101BCE10) and its resume state
    // (0x101BE240 -> +0xA8 / +0xAC): event 6 after the 0.7 s transition, else back (7)
    Universe* u = Universe::instance();
    if (!u || u->saves().loadingProfile()) return;
    if (u->saves().hasProfile()) {
        stateToLoad_ = u->saves().resumeWog();
        mapToLoad_ = u->saves().resumeMapId();
        if (stateToLoad_ != 0) {
            transitionQueue(6, kTransition, selection_);
            return;
        }
    }

    machine_.post(7);
}

void MainMenu::slotEraseUpdate() {
    // 0x101AA460: once the save manager is idle (0x101BD0A0): 6 when the slot is empty, else 7
    Universe* u = Universe::instance();
    if (!u || u->saves().erasing()) return;
    machine_.post(u->saves().slotInfo(u32(selection_)).present ? 7 : 6);
}

void MainMenu::readyEnter() {
    // 0x101AC6C0 -> the game flow's 0x1019CDE0: the local players made before event 9
    if (zd_GameFlow* flow = zd_GameFlow::instance()) flow->playersMake();
}

}  // namespace rabbids
