#include "Rabbids/UserInterface/Menus/MainMenu/MainMenu.h"

#include <cstdio>
#include <array>
#include <cstring>

#include "Rabbids/Library/Library.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/UserInterface/Menus/MainMenu/MenuControls.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Camera/ViewportManager.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Triggers/ActivatorEvent.h"
#include "Rabbids/UserInterface/StringStruct.h"

// MainMenu (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   main_menu.cpp                  (no class of its own)
//   main_menu_launcher.cpp         (no class of its own)
//   main_menu_loading.cpp          (no class of its own)

namespace Rabbids {

// rabbids' PC menus (GF+0xCC): the machine, the start screen, the top menu, the pause list and the
// menu music. The options pages are main_menu_options.cpp, the save slots main_menu_slots.cpp.
namespace {
constexpr f32 kTransition = 0.7f;  // 0x3F333333: a page's selection transition

bool inSession() {
    Universe* u = Universe::instance();
    return u && (u->gameFlow().flags() & 1u);
}
}  // namespace

MainMenu::MainMenu() {
    // 0x101A16C0: the states and transitions in its order (a parent's first child its default)
    StateMachine& m = machine_;
    using D = StateMachine::Delegate;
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
    m.stateAdd(kSlotsRoot, kRoot, h(&MainMenu::slotsRootEnter), [](f32) { menuListsHide(); });  // 0x101ACC20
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
        kMapLauncher, kRoot, h(&MainMenu::mapLauncherEnter), [](f32) { menuListsHide(); },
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
    StateMachine& o = overlay_;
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
    if (GameFlow* flow = GameFlow::instance()) {
        const GameManager* gm = GameManager::instance();
        flow->firePlayersSet(gm && !gm->hudGaugesShown() ? 0x240u : 0x180u);  // 0x101A0990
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
    menuEvent(8, "displaySoloMultiScrollbarEvent", {"0"});
    menuEvent(7, "displaySoloMultiScrollbarDRCEvent", {"0"});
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
    menuEvent(8, "displaySoloMultiScrollbarEvent", {"0"});
    menuEvent(7, "displaySoloMultiScrollbarDRCEvent", {"0"});
    menuEvent(8, "hideEverythingEvent", {""});
    menuEvent(7, "hideEverythingEvent", {""});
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
    menuEvent(8, "displaySoloMultiScrollbarEvent", {"0"});
    menuEvent(7, "displaySoloMultiScrollbarDRCEvent", {"0"});
}

void MainMenu::transitionQueue(i32 event, f32 seconds, i32 selection) {
    transitionEvent_ = event;
    transitionTime_ = seconds;
    menuTransitionShow(selection);  // 0x101AFAD0
}

void MainMenu::musicSet(bool on) {
    // 0x101AF840: SND_Mus_StartScreen($91D).obj (8B0108E4, in _kit_fixe), its sound kit (MDF 0x16).
    // On: unless its instance (+0xA4) still plays, item 0 (item 1 with the online skin, 0x102DC9D0(0),
    // never here) played following that object, flags 0. Off: the instance stopped, then whatever of
    // items 0 and 1 still follows the object (SND_Stop)
    if (!g_AIFunctionTable || !g_ai_EngineInterface) return;
    OBJ* source = g_ai_EngineInterface->levelObjectGet(0x8B0108E4);
    MDF* kit = source ? g_AIFunctionTable->OBJ_MDFGet(source, 0x16, 0) : nullptr;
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
            for (i64 i = 0; MDF* m = ai.WOR_MDFGetByIndex(w, 0x28, i); ++i)
                if (ai.MDF_IDGet(m) == 10) ai.MDF_ControlApplySet(m, 0);
    }

    // 0x101990B0 (the menu controller's): the movies' glyph set, sent before the prompt shows, so
    // that a pad connected and untouched has "Press <8>" drawn as the pad's button
    if (PlayerManager* pm = PlayerManager::instance()) pm->initializeEventSend();

    // The prompt: the menu bank's rank 0x9D ("Press <8> to start"; '<' becomes '4' when the pad's
    // buttons are swapped, never on PC)
    const std::string prompt = menuText(0x9D);
    menuEvent(8, "displayStartScreenEvent", {"1", "0", prompt.c_str()});
    menuEvent(7, "displayStartScreenEvent", {"1", "0", prompt.c_str()});
    if (g_AIFunctionTable) g_AIFunctionTable->SND_InstanceParamSet(0, 0xA9, 0.0f);  // slib::ai vt+0x88(0, 0xA9, 0)

    // (+0xC4 = 0x80: the controller's; the first time (+0x9C) the error interface's or the tracking's
    // start: not mirrored)
    startScreenShown_ = true;
    musicSet(true);  // 0x101AF840(1)
}

void MainMenu::startScreenExit() {
    // 0x101AF180 (the controller's +0xC4: T122)
    menuEvent(8, "displayStartScreenEvent", {"0"});
    menuEvent(7, "displayStartScreenEvent", {"0"});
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
    const i32 code = menuInputRead(&selection_, 0, &timer_, false, 0xFFFF);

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
        menuPopupHide(false);
        popupShown_ = false;
        menuSound(3);
        menuEvent(8, "resetSoloMultiEvent", {});  // 0x101AFA20
        menuEvent(8, "displaySoloMultiScrollbarEvent", {"0"});
        menuEvent(7, "displaySoloMultiScrollbarDRCEvent", {"0"});
        machine_.post(6);
        popup_ = false;
    }
}

// --- The start screen's idle movie (6) ---

OBJ* MainMenu::attractObject() const {
    // 0x101A7800 / 0x101A7890 / 0x101A7690 each ask ai::EngineInterface vt+0x18 for the object the
    // universe's m_LoadingCine (+0x54, which a continue's loading screen plays too) names, the one
    // the level state's loads made
    const Universe* u = Universe::instance();
    const u32 key = u ? u->loadingCine() : 0;

    return key && g_ai_EngineInterface ? g_ai_EngineInterface->levelObjectGet(key) : nullptr;
}

void MainMenu::attractEnter() {
    // 0x101A7800: the start screen's music off (0x101AF840(0)), the movie's flag (+0x240) set, and the
    // cinematic's object initialised again (its event back at its start), applied and not rendered
    musicSet(false);
    attract_ = true;
    FlowEvent note{FlowEvent::kNote};  // (tools: the flow log's note)
    std::snprintf(note.text, sizeof(note.text), "menu: the start screen's idle movie begins (idle %.2f s)", idle_);
    flowLogAdd(note);
    if (OBJ* object = attractObject()) {
        object->reinit();                 // vt+0xB0
        object->controlApplySet(true);    // vt+0x6C
        object->controlRenderSet(false);  // vt+0x74
    }
}

void MainMenu::attractExit() {
    // 0x101A7890: the music back on (0x101AF840(1)), the flag cleared, the object initialised again
    // (its event stopped), applied off and not rendered
    musicSet(true);
    attract_ = false;
    FlowEvent note{FlowEvent::kNote};
    std::snprintf(note.text, sizeof(note.text), "menu: the start screen's idle movie ends");
    flowLogAdd(note);
    if (OBJ* object = attractObject()) {
        object->reinit();
        object->controlApplySet(false);
        object->controlRenderSet(false);
    }
}

void MainMenu::attractUpdate() {
    // 0x101A7690: any pad's Start, A, B, X or Y just pressed (0x101A13A0 with 0x200, 1, 2, 4, 8) or
    // any key of the keyboard table (0x100013D0) ends it: with an object that has its event, the
    // cinematic's interface off (0x1014DCA0(0): the render-parameter block 0x1A5), then event 0x1E.
    // Without input: no object is over at once; an object that isn't applied yet (its apply bit,
    // vt+0x68, comes after the call: the object pass) is applied again and the update goes no
    // further; once applied, its event over (the instance's +0xFC) posts 0x1E
    OBJ* object = attractObject();
    const PlayerManager* pm = PlayerManager::instance();
    const bool input = padsJustPressed(0x200) || padsJustPressed(1) || padsJustPressed(2) || padsJustPressed(4) ||
                       padsJustPressed(8) || (pm && pm->keySlotJustPressed() != -1);

    if (input) {
        if (object && instanceOf<ActivatorEvent>(object))
            if (MDF* bars = g_AIFunctionTable->WOR_MDFGetByID(0x28, 0x1A5))
                g_AIFunctionTable->MDF_ControlApplySet(bars, 0);
    } else if (object) {
        if (!object->controlAppliedGet()) {
            object->controlApplySet(true);
            object->controlRenderSet(false);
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
    menuSound(1);
    menuEvent(8, "resetSoloMultiEvent", {});
    menuEvent(8, "displaySoloMultiScrollbarEvent", {"0"});
    menuEvent(7, "displaySoloMultiScrollbarDRCEvent", {"0"});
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
    menuEvent(8, "displayLoadingScreenEvent", {"0"});
    menuEvent(9, "displaySavingScreenEvent", {"0"});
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
            bank && g_ai_EngineInterface ? g_ai_EngineInterface->objectGet(bank) : nullptr, 7, 0x33, 0);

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
    menuEvent(8, "displaySoloMultiEvent", {"0"});
    menuEvent(7, "displaySoloMultiDRCEvent", {"0"});
    const PlayerManager* pm = PlayerManager::instance();
    const u32 bank = pm ? pm->localizationMenuBank() : 0;
    OBJ* owner = bank && g_ai_EngineInterface ? g_ai_EngineInterface->objectGet(bank) : nullptr;
    std::string box;

    for (i32 rank : {0x44, 0x45, 0x46}) box += "\n\n" + StringStruct::textOf(owner, 8, rank, 0);
    menuEvent(7, "displayMultiInfoTextBoxDRCEvent", {"1", box.c_str()});
}

void MainMenu::topShow() {
    // 0x101ADC40: CAMPAIGN, (Uplay when UbiServices is up: [I] no UbiServices here, T128), OPTIONS,
    // (the developer's MAP LAUNCHER with the universe's +0x113A), QUIT
    MenuList list;
    list.add(1, 0, 2);
    list.add(0xB, 3, 0xC);
    if (const Universe* universe = Universe::instance(); universe && universe->mapLauncher())
        list.addText("MAP LAUNCHER", 4, "");  // 0x10006380(L"MAP LAUNCHER", 4, 0), with +0x113A
    list.add(0xB1, 6, 0xB2);
    list.show(selection_, 0, false, true);
    menuEvent(7, "displaySoloMultiDRCEvent", {"1", "0"});
    menuEvent(8, "hideMultiplayerElementsEvent", {});
    menuEvent(7, "hideMultiplayerElementsDRCEvent", {});
}

void MainMenu::quitPopupShow() {
    const std::string title = menuText(0x105), yes = menuText(0x53), no = menuText(0x54);
    menuPopupShow(title, yes, no, popupChoice_ ? 1 : 0, false);
    popupShown_ = true;
}

void MainMenu::topUpdate() {
    // 0x101ADD70
    if (selection_ == -1) {
        selection_ = topSelection_;
        topShow();
    }

    if (!quitPopup_) {
        const i32 code = menuInputRead(&selection_, menuListCount(), &timer_, false, 0xFFFF);
        i32 shown = selection_;
        switch (code) {
            case kMenuConfirm:
            case kMenuStart:
                menuSound(2);
                topSelection_ = selection_;
                switch (menuListAction(selection_)) {
                    case 0:  // CAMPAIGN: the save slots (event 6), the camera's transition 0 and cue 5
                        transitionQueue(6, kTransition, selection_);
                        if (OutgameManager* out = OutgameManager::instance())
                            if (out->transition(0)) menuSound(5);
                        return;
                    case 3:  // OPTIONS: event 0xA, transition 3 (empty on PC)
                        transitionQueue(0xA, kTransition, selection_);
                        if (OutgameManager* out = OutgameManager::instance())
                            if (out->transition(3)) menuSound(5);
                        return;
                    case 6:  // QUIT: its popup on "No" (cue 2 again)
                        menuSound(2);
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
                menuSound(3);
                transitionEvent_ = 7;
                shown = -1;

                break;
            case kMenuDown:
            case kMenuUp:
            case kMenuStickDown:
            case kMenuStickUp:
                menuSound(0);
                topShow();
                return;
            default:
                return;
        }

        transitionTime_ = kTransition;
        menuTransitionShow(shown);
        return;
    }

    // The exit popup: Yes quits (DisplayInterface vt+0x48), No or back closes it, the arrows toggle it
    const i32 code = menuInputRead(&selection_, menuListCount(), &timer_, false, 0xFFFF);
    switch (code) {
        case kMenuConfirm:
        case kMenuStart:
            menuSound(2);
            if (!popupChoice_) {
                if (g_lynutils_DisplayInterface) g_lynutils_DisplayInterface->quit();
                return;
            }

            quitPopup_ = false;
            break;
        case kMenuBack:
            menuSound(3);
            quitPopup_ = false;
            break;
        case kMenuRight:
        case kMenuLeft:
        case kMenuStickRight:
        case kMenuStickLeft:
            popupChoice_ = !popupChoice_;
            menuSound(0);
            quitPopupShow();
            return;
        default:
            return;
    }

    menuPopupHide(true);
    selection_ = popupRow_;
    popupShown_ = false;
    popupRow_ = -1;
}

// --- The pause list (0x1F) ---

void MainMenu::pauseEnter() {
    // 0x101ACF90: the saved selection, the title shown, the list sent at the next update
    selection_ = pauseSelection_;
    timer_ = 0;
    menuEvent(8, "displayTitleEvent", {"1"});
    popup_ = false;
    popupChoice_ = true;
    pauseRedisplay_ = true;
}

void MainMenu::pauseExit() {
    // 0x101ACFF0: the popup, the GamePad's pause, the list and the title hidden
    menuPopupHide(false);
    popupShown_ = false;
    menuEvent(7, "displayPauseScreenEvent", {"0"});
    menuEvent(8, "displaySoloMultiEvent", {"0"});
    menuEvent(7, "displaySoloMultiDRCEvent", {"0"});
    menuEvent(8, "displayTitleEvent", {"0"});
}

void MainMenu::pauseShow() {
    // 0x101B03E0: RESUME, OPTIONS, (Uplay with UbiServices: T128), QUIT
    MenuList list;
    list.add(0x55, 5, 0x72);
    list.add(0x39, 3, 0x0C);
    list.add(0x56, 6, 0x71);
    list.show(selection_, 0, false, true);
    menuEvent(7, "displaySoloMultiDRCEvent", {"1", "1"});
    menuEvent(8, "hideMultiplayerElementsEvent", {});
    menuEvent(7, "hideMultiplayerElementsDRCEvent", {});
}

void MainMenu::pausePopupShow() {
    const std::string title = menuText(0x104), yes = menuText(0x53), no = menuText(0x54);
    menuPopupShow(title, yes, no, popupChoice_ ? 1 : 0, false);
    popupShown_ = true;
}

void MainMenu::resume() {
    // 0x101AD5F0: the saved selections dropped, the transition frame, the game flow's event 0x13
    pauseSelection_ = 0;
    optionsSelection_ = 0;
    menuTransitionShow(selection_);
    if (GameFlow* flow = GameFlow::instance()) flow->post(0x13);
}

void MainMenu::pauseUpdate() {
    // 0x101ACF40 -> 0x101AD630 (single player; 0x101AD0E0 is the multiplayer's), then the list sent
    // again when asked (+0x24C)
    const u32 count = popup_ ? 2 : menuListCount();
    const i32 code = menuInputRead(&selection_, count, &timer_, false, 0xFFFF);
    const auto closePopup = [this] {
        menuPopupHide(false);
        selection_ = pauseSelection_;
        popupShown_ = false;
        popup_ = false;
    };

    switch (code) {
        case kMenuStart:
            // Pad Start resumes, from the list or its popup (which it closes, whichever button is on)
            if (inSession()) {
                if (popup_) {
                    menuPopupHide(false);
                    popupShown_ = false;
                    selection_ = pauseSelection_;
                }

                menuSound(2);
                resume();
                break;
            }

            [[fallthrough]];
        case kMenuConfirm:
            menuSound(2);
            if (!popup_) {
                pauseSelection_ = selection_;
                switch (menuListAction(selection_)) {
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
                menuPopupHide(false);
                const i32 row = pauseSelection_;
                popupShown_ = false;
                selection_ = row;
                pauseSelection_ = 0;
                popup_ = false;
                menuTransitionShow(row);
                menuEvent(8, "displayTitleEvent", {"0"});
                if (GameFlow* flow = GameFlow::instance()) flow->quitToMenu();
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
            menuSound(3);
            resume();
            break;
        case kMenuDown:
        case kMenuUp:
        case kMenuStickDown:
        case kMenuStickUp:
            if (!popup_) {
                menuSound(0);
                pauseRedisplay_ = true;
            }

            break;
        case kMenuRight:
        case kMenuLeft:
        case kMenuStickRight:
        case kMenuStickLeft:
            if (popup_) {
                popupChoice_ = !popupChoice_;
                menuSound(0);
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
    if (GameFlow* flow = GameFlow::instance()) flow->playersMake();
}

// The developer's level list, the menu machine's state 0xA (enter 0x101ACAA0, exit 0x101ACC20,
// update 0x101AC930; its list 0x101AC7D0): the top menu's MAP LAUNCHER row (action 4, shown only with
// the Universe's +0x113A, which nothing in retail sets) lists the Universe's m_missionList, the 26
// rabbids::mapLauncherParams {m_wogKey, m_wogName} of rabbids_Universe.reflx, and loads the chosen
// level state as a new session. ZD_MAP_LAUNCHER=1 (or ZD_DEBUG=launcher) sets +0x113A.
namespace {
const std::vector<Universe::MapLauncherEntry>& entries() {
    static const std::vector<Universe::MapLauncherEntry> none;
    const Universe* universe = Universe::instance();
    return universe ? universe->mapLauncherList() : none;
}
}  // namespace

void MainMenu::mapLauncherShow() {
    // 0x101AC7D0 -> 0x10008490(names, count, selection, &start, ...): the start row scrolled to keep the
    // selection in view, the eight rows from it and the footer BACK-style pair "Previous" / "Load"
    const std::vector<Universe::MapLauncherEntry>& list = entries();
    const u32 count = u32(list.size());
    const u32 selection = u32(selection_);
    u32 start = launcherStart_;

    if (start == 0 || start < selection) {
        if (count > 7 && count - 7 > start && start + 6 <= selection) {
            start = selection < count - 1 ? selection - 5 : count - 7;
            launcherStart_ = start;
        }
    } else if (selection == 0) {
        launcherStart_ = start = 0;
    } else {
        launcherStart_ = start = selection - 1;
    }

    std::array<std::string, 21> a{};
    a[0] = "1";
    a[1] = std::to_string(i32(selection - start) + 1);
    a[2] = "0";
    a[3] = "0";
    a[4] = "0";  // 0x102DC9D0(0): the online (Uplay) menu skin
    for (u32 j = 0; j < 8; ++j)
        if (start + j < count) a[6 + j] = list[start + j].name;  // "%s" (0x10319798)
    a[14] = "4";
    a[15] = "Previous";
    a[16] = "5";
    a[17] = "Load";
    a[18] = "10";
    a[19] = "";
    a[20] = "0";
    std::array<const char*, 21> argv{};
    for (size_t j = 0; j < a.size(); ++j) argv[j] = a[j].c_str();
    if (g_FIRe_FIRe_Interface) g_FIRe_FIRe_Interface->eventCall(8, "displaySoloMultiEvent", 21, argv.data());
    menuEvent(7, "displaySoloMultiDRCEvent", {"1", "0"});
    menuEvent(8, "hideMultiplayerElementsEvent", {});
    menuEvent(7, "hideMultiplayerElementsDRCEvent", {});
}

void MainMenu::mapLauncherEnter() {
    // 0x101ACAA0: the selection, the start row and the input's timer cleared, the list shown
    selection_ = 0;
    launcherStart_ = 0;
    timer_ = 0;
    mapLauncherShow();
}

void MainMenu::mapLauncherUpdate() {
    // 0x101AC930
    const i32 count = i32(entries().size());
    const i32 code = menuInputRead(&selection_, u32(count), &timer_, false, 0xFFFF);
    switch (code) {
        case kMenuConfirm:
        case kMenuStart: {
            menuSound(2);
            if (selection_ < 0 || selection_ >= count) return;
            const Universe::MapLauncherEntry& entry = entries()[size_t(selection_)];

            // The name holds "M0" or "M1" (every shipped entry does) -> a single-player start; else the
            // versus flag (GF+0x84 bit 6) would be set. 0x101AFEE0(&{wogKey}, 0, versus, !versus): the state
            // to load (+0xA8), no map (+0xAC), the flag, and +0xB4 = the developer's list
            const bool versus =
                entry.name.find("M0") == std::string::npos && entry.name.find("M1") == std::string::npos;
            stateToLoad_ = entry.wogKey;
            mapToLoad_ = 0;
            if (GameFlow* flow = GameFlow::instance()) flow->flagsSet(GameFlow::kFlagMultiplayer, versus);
            developerList_ = !versus;
            machine_.post(6);  // -> 0x1D, a game chosen

            break;
        }
        case kMenuBack:
            // The top menu again after the transition (event 7, 0.7 s), its frame shown (0x101AFAD0(-1))
            menuSound(3);
            transitionQueue(7, 0.7f, -1);
            break;
        case kMenuDown:
        case kMenuUp:
        case kMenuStickDown:
        case kMenuStickUp:
            menuSound(0);
            mapLauncherShow();
            break;
        default:
            break;
    }
}

// rabbids' PC menus (GF+0xCC): the loading and saving screens on the HUD_MENU movie (FIRe's player
// 8, its MC_LOADING: the title twice, offset, over the screen's corner) and the saving movie
// (player 9), which the game flow's update shows (0x101A0D00, Rabbids/Flow/GameFlow/GameFlow.cpp).
// docs/gameplay/flow/streaming.md, The loading text.
void MainMenu::loadingScreenShow(bool full, const std::string& text) {
    // 0x101A4420. [I] The full screen (the game flow's +0x20: its loading states) first takes the
    // game players' cameras out of the views (the views manager's +0x8C 1, then 2 without 4, each
    // with its layout 0x102DF440) and switches the TV's view off (0x102DF750(0), 0x102E0020:
    // lynutils::DisplayInterface vt+0x40), which the menu's close gives back (0x101A6B30, from the
    // loading's end 0x1019DB40): neither half is mirrored (docs/deviations.md T168)
    // Single player (the game flow's +0x84 without 0x40): the four strings, the last the full
    // screen's (the movie's needBackground: its mc_MenuChoose hidden);
    // [I] the multiplayer's twenty (its players' texts, 0x101A69E0) aren't mirrored, nor is its
    // banner's string (0x102FDC20 into a buffer nothing reads here)
    Universe* u = Universe::instance();
    if (!(u && (u->gameFlow().flags() & GameFlow::kFlagMultiplayer)))
        menuEvent(8, "displayLoadingScreenEvent", {"1", "0", text.c_str(), full ? "1" : "0"});
    menuEvent(9, "displaySavingScreenEvent", {"0"});
}

void MainMenu::savingScreenShow(bool paused, const std::string& text) {
    // 0x101A48B0: with the saving movie running (FIRe vt+0x34(9)) its screen and the loading screen
    // hidden; without it, the text on the loading screen
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (fire && fire->movieRunGet(9)) {
        menuEvent(9, "displaySavingScreenEvent", {"1", text.c_str(), paused ? "1" : "0"});
        menuEvent(8, "displayLoadingScreenEvent", {"0"});
    } else {
        menuEvent(8, "displayLoadingScreenEvent", {"1", "0", text.c_str(), paused ? "1" : "0"});
    }
}

void MainMenu::loadingScreensHide() {
    // 0x101A6BC0
    menuEvent(8, "displayLoadingScreenEvent", {"0"});
    menuEvent(9, "displaySavingScreenEvent", {"0"});
}

}  // namespace Rabbids
