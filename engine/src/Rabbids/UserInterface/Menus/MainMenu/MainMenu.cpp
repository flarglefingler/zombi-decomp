#include "Rabbids/UserInterface/Menus/MainMenu/MainMenu.h"

#include <cstdio>
#include <array>
#include <cstring>

#include "Rabbids/Coop/CoopLink.h"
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
#include "Rabbids/UserInterface/DialogManager.h"

// MainMenu (source): the PC menus' machine (GF+0xCC), its states' handlers and the loading and saving screens.
//   - The constructor builds the two machines: the menu's pages (state ids in MainMenu.h) and the overlays'.
//   - The start screen ("Press <8> to start"), its idle attract movie and the profile's wait (the first pages).
//   - The top menu (Campaign, Options, Quit; the developer's Map Launcher) and the in-game pause list.
//   - The slots' parents (the listing, the continue's load, the erase) and the ready state.
//   - The developer's level list (the map launcher's state), the menu music and the loading / saving screens.
// The options pages are MainMenuOptions.cpp, the save slots MainMenuSlots.cpp, the input and the lists
// MenuControls.cpp.
// Was: main_menu.cpp, main_menu_launcher.cpp, main_menu_loading.cpp (folded together in wave 4; each part keeps its
// own comments, addresses and markers; docs/after-finishing/target-structure.csv).

namespace Rabbids {

// rabbids' PC menus (GF+0xCC): the machine, the start screen, the top menu, the pause list and the
// menu music. The options pages are MainMenuOptions.cpp, the save slots MainMenuSlots.cpp.
namespace {
// GF+0x84 bit 0: a game session runs (the menu cues' and the backgrounds' test). [I] Named by its use.
constexpr u32 kFlagInSession = 1u;

// The FIRe players the reset switches on (GameFlow::firePlayersSet masks: one bit per player, 0x101A0990)
constexpr u32 kFirePlayersVideo = 0x240u;  // players 6 and 9: a video's (the start screen without the HUD's gauges)
constexpr u32 kFirePlayersMenu = 0x180u;   // players 7 and 8: HUD_MENU_COMMANDER and HUD_MENU

// The views manager's flag bits the reset changes (ViewportManager::flags, +0x8C)
constexpr u32 kViewsCleared = ViewportManager::kFlagCleared;                // 4: cleared
constexpr u32 kViewsApplicationReady = ViewportManager::kFlagApplicationReady;  // 2: set

// The overlay machine's events (0x101A38E0). [I] The names are ours: what the transition they start does.
constexpr i32 kOverlayEventDone = 6;       // a screen is done: back to nothing shown
constexpr i32 kOverlayEventLostPad = 0x19;  // a lost pad's screen (overlayUpdate's event, 0x101B0190)
constexpr i32 kOverlayEventScreen8 = 0x1A;  // the screen of state 8 (0x101AA9A0): not mirrored
constexpr i32 kOverlayEventScreen9 = 0x1B;  // the screen of state 9 (0x101AA790): not mirrored

// The game flow's event that leaves the pause (GameFlow::kEventResume, 0x101AD5F0)
constexpr i32 kFlowEventResume = 0x13;

// The music (0x101AF840: SND_Mus_StartScreen). [I] The names are ours.
constexpr u32 kStartScreenMusicObject = 0x8B0108E4;  // SND_Mus_StartScreen($91D).obj, in _kit_fixe
constexpr i32 kSoundKitModifier = 0x16;              // the object's sound kit (MDF class 0x16)
constexpr i32 kMusicItem = 0;                        // the kit's item played
constexpr i32 kMusicItemOnlineSkin = 1;  // the online skin's item (never played here), stopped with item 0
constexpr i32 kMusicLayerParameter = 0xA9;  // the sound parameter of the screen's layer (0x101AEB30...)
constexpr f32 kMusicLayerStartScreen = 0.0f;  // the start screen
constexpr f32 kMusicLayerTop = 1.0f;  // the top menu
constexpr f32 kMusicLayerSlots = 2.0f;  // the save screen's layer

// The worlds' render-parameter blocks the start screen switches off (WOR_CountGet / WOR_MDFGetByIndex)
constexpr i32 kRenderParameterClass = 0x28;  // the modifier class of the render-parameter blocks
constexpr i32 kFadeBlackId = 10;  // the ID of FadeBlack
constexpr i32 kCinematicInterfaceId = 0x1A5;  // the render-parameter block the attract movie's end switches off

// The start screen's (0x101AEB30) and the attract movie's (0x101A7690) numbers
constexpr i32 kStartPromptRank = 0x9D;  // "Press <8> to start"
constexpr u32 kPadStart = 0x200;  // padsJustPressed's masks (0x101A13A0): pad Start
constexpr u32 kPadA = 1;  // pad A
constexpr u32 kPadB = 2;  // pad B
constexpr u32 kPadX = 4;  // pad X
constexpr u32 kPadY = 8;  // pad Y

// The profile's wait (0x101AAB30): the loading screen's text and its delay
constexpr f32 kProfileLoadingDelay = 0.5f;  // seconds before the loading screen shows
constexpr i32 kLoadingTextFile = 7;  // the bank's file of the loading texts
constexpr i32 kProfileLoadingRank = 0x33;  // the rank of the profile's loading text

// The top menu (0x101ADC40) and the pause list (0x101B03E0): the action each row returns (menuListAction)
// [I] The names are ours: what the row does.
enum ListAction : i32 {
    kActionCampaign = 0,  // the save slots
    kActionMultiplayer = 1,  // not in the PC list; ours: CO-OP CAMPAIGN (T548)
    kActionUplay = 2,  // not in this list
    kActionOptions = 3,
    kActionMapLauncher = 4,  // the developer's list (only with the universe's +0x113A)
    kActionResume = 5,
    kActionQuit = 6,
};

// The rows' label and description ranks (the menu bank, file 5): list.add(label, action, description)
constexpr i32 kTopCampaignLabel = 1;
constexpr i32 kTopCampaignDescription = 2;
constexpr i32 kOptionsLabel = 0xB;  // the top menu's OPTIONS
constexpr i32 kOptionsDescription = 0xC;
constexpr i32 kTopQuitLabel = 0xB1;
constexpr i32 kTopQuitDescription = 0xB2;
constexpr i32 kPauseResumeLabel = 0x55;
constexpr i32 kPauseResumeDescription = 0x72;
constexpr i32 kPauseOptionsLabel = 0x39;
constexpr i32 kPauseQuitLabel = 0x56;
constexpr i32 kPauseQuitDescription = 0x71;

// The exit popups' titles (the buttons are MainMenu::kTextYes / kTextNo)
constexpr i32 kQuitPopupTitle = 0x105;  // the top menu's
constexpr i32 kPauseQuitPopupTitle = 0x104;  // the pause list's

// The GamePad's info box (0x101AE2B0): file 8's ranks, each after "\n\n"
constexpr i32 kInfoTextFile = 8;
constexpr i32 kInfoBoxFirstRank = 0x44;
constexpr i32 kInfoBoxSecondRank = 0x45;
constexpr i32 kInfoBoxThirdRank = 0x46;

// The developer's level list (0x101AC7D0 -> 0x10008490): eight rows shown from the start row, in the event's 21 strings
constexpr u32 kEventStringCount = 21;  // displaySoloMultiEvent's strings
constexpr u32 kVisibleRows = 8;  // the rows shown from the start row
constexpr u32 kStringSelectedRow = 1;  // the selected row, counted from the start row, plus 1
constexpr u32 kStringFirstRow = 6;  // the first of the eight row strings
constexpr u32 kStringFirstButton = 14;  // the footer's three buttons: a style string, then its label
constexpr u32 kScrollLastStart = 7;  // [I] the start row's last position: the count minus this
constexpr u32 kScrollFollow = 6;  // [I] the selection this far from the start row moves it
constexpr u32 kScrollBehind = 5;  // [I] the start row follows the selection at this distance

bool inSession() {
    Universe* universe = Universe::instance();
    return universe && (universe->gameFlow().flags() & kFlagInSession);
}
}  // namespace

// The constructor stays whole (126 lines): it is the DLL's state table, 0x101A16C0, in its order, and a cut would
// move the order of the stateAdd / transitionAdd calls.
MainMenu::MainMenu() {
    // 0x101A16C0: the states and transitions in its order (a parent's first child its default)
    StateMachine& machine = machine_;
    using Delegate = StateMachine::Delegate;
    const auto handler = [this](void (MainMenu::*member)()) -> Delegate {
        return [this, member](f32) { (this->*member)(); };
    };
    machine.stateAdd(kRoot, -1);
    machine.stateAdd(kStartScreen, kRoot, handler(&MainMenu::startScreenEnter), handler(&MainMenu::startScreenExit),
                     handler(&MainMenu::startScreenUpdate));
    machine.transitionAdd(kStartScreen, kProfileWait, kEventForward);
    machine.transitionAdd(kStartScreen, kAttract, kEventAttract);
    machine.stateAdd(kProfileWait, kRoot, handler(&MainMenu::profileWaitEnter), handler(&MainMenu::profileWaitExit),
                     handler(&MainMenu::profileWaitUpdate));
    machine.transitionAdd(kProfileWait, kTop, kEventForward);
    machine.stateAdd(kPause, kRoot, handler(&MainMenu::pauseEnter), handler(&MainMenu::pauseExit),
                     handler(&MainMenu::pauseUpdate));
    machine.transitionAdd(kPause, kOptions, kEventOptions);
    machine.transitionAdd(kRoot, kPause, kEventPause);

    // [I] 0x101AF790, the multiplayer's (not reached in single player); ours: the CO-OP CAMPAIGN pages in it
    // (MainMenuCoop.cpp, docs/after-finishing/coop.md 12.25, T548), with their ways out: back to the top menu, a new game's
    // ready state, a continue's wait
    machine.stateAdd(kMultiplayer, kRoot, handler(&MainMenu::coopEnter), handler(&MainMenu::coopExit),
                     handler(&MainMenu::coopUpdate));
    machine.transitionAdd(kMultiplayer, kStartScreen, kEventBackToStartScreen);
    machine.transitionAdd(kMultiplayer, kTop, kEventBack);
    machine.transitionAdd(kMultiplayer, kReadyRoot, kEventForward);
    machine.transitionAdd(kMultiplayer, kContinueLoad, kEventContinue);
    machine.transitionAdd(kRoot, kMultiplayer, kEventMultiplayer);
    machine.stateAdd(kTop, kRoot, handler(&MainMenu::topEnter), handler(&MainMenu::topExit),
                     handler(&MainMenu::topUpdate));
    machine.transitionAdd(kTop, kMapLauncher, kEventMapLauncher);
    machine.transitionAdd(kTop, kOptions, kEventOptions);
    machine.transitionAdd(kTop, kDebug, kEventDebug);
    machine.transitionAdd(kTop, kSlotsRoot, kEventForward);
    machine.transitionAdd(kTop, kStartScreen, kEventBack);
    machine.stateAdd(kSlotsRoot, kRoot, handler(&MainMenu::slotsRootEnter),
                     [](f32) { menuListsHide(); });  // 0x101ACC20

    machine.stateAdd(kSlotsRefresh, kSlotsRoot, handler(&MainMenu::slotsRefreshEnter), {},
                     handler(&MainMenu::slotsRefreshUpdate));
    machine.transitionAdd(kSlotsRefresh, kSlots, kEventForward);
    machine.stateAdd(kSlots, kSlotsRoot, handler(&MainMenu::slotsEnter), {}, handler(&MainMenu::slotsUpdate));
    machine.transitionAdd(kSlots, kTop, kEventBack);
    machine.transitionAdd(kSlots, kReadyRoot, kEventForward);
    machine.transitionAdd(kSlots, kContinueLoad, kEventContinue);
    machine.transitionAdd(kSlots, kSlotErase, kEventErase);
    machine.stateAdd(kContinueLoad, kSlotsRoot, {}, {}, handler(&MainMenu::continueLoadUpdate));
    machine.transitionAdd(kContinueLoad, kSlotsRefresh, kEventBack);
    machine.transitionAdd(kContinueLoad, kReadyRoot, kEventForward);
    machine.stateAdd(kSlotErase, kSlotsRoot, {}, {}, handler(&MainMenu::slotEraseUpdate));
    machine.transitionAdd(kSlotErase, kSlotsRefresh, kEventBack);
    machine.transitionAdd(kSlotErase, kSlotsRefresh, kEventForward);

    // 0x101ACAA0 / 0x101ACC20 / 0x101AC930: the developer's level list (the top menu's action 4 with the
    // universe's +0x113A debug flag, off in retail; ZD_MAP_LAUNCHER)
    machine.stateAdd(
        kMapLauncher, kRoot, handler(&MainMenu::mapLauncherEnter), [](f32) { menuListsHide(); },
        handler(&MainMenu::mapLauncherUpdate));
    machine.transitionAdd(kMapLauncher, kTop, kEventBack);
    machine.transitionAdd(kMapLauncher, kReadyRoot, kEventForward);
    machine.stateAdd(kReadyRoot, kRoot);
    machine.stateAdd(kReady, kReadyRoot, handler(&MainMenu::readyEnter));

    // [I] 0x101AB7B0... the developer pages (no retail path posts 0xB)
    machine.stateAdd(kDebug, kRoot);
    machine.transitionAdd(kDebug, kTop, kEventBack);
    machine.stateAdd(kDebugList, kDebug);
    machine.transitionAdd(kDebugList, kDebugPage, kEventForward);
    machine.transitionAdd(kDebugList, kTop, kEventForward);
    machine.stateAdd(kDebugPage, kDebug);

    // 0x101AAA90
    machine.stateAdd(kOptionsRoot, kRoot, handler(&MainMenu::optionsRootEnter),
                     [this](f32) { optionsSnapshot_.clear(); });
    machine.stateAdd(kOptions, kOptionsRoot, handler(&MainMenu::optionsEnter), {}, handler(&MainMenu::optionsUpdate));

    // 0x101A6CA0 / 0x101A6CC0: back to the pause in session, else to the top menu
    machine.transitionAdd(kOptions, kPause, kEventBack, [] { return inSession(); });
    machine.transitionAdd(kOptions, kTop, kEventBack, [] { return !inSession(); });
    machine.transitionAdd(kOptions, kController, kEventController);
    machine.transitionAdd(kOptions, kControls, kEventControls);
    machine.transitionAdd(kOptions, kKeyboardMouse, kEventKeyboardMouse);
    machine.transitionAdd(kOptions, kDisplay, kEventDisplay);
    machine.transitionAdd(kOptions, kSound, kEventSound);
    machine.transitionAdd(kOptions, kLanguage, kEventLanguage);
    machine.transitionAdd(kOptions, kCredits, kEventCredits);
    machine.transitionAdd(kOptions, kRewards, kEventRewards);
    machine.stateAdd(kController, kOptionsRoot, handler(&MainMenu::controllerEnter), handler(&MainMenu::controlsExit),
                     handler(&MainMenu::controllerUpdate));
    machine.transitionAdd(kController, kOptions, kEventBack);
    machine.stateAdd(kControls, kOptionsRoot, handler(&MainMenu::controlsEnter), handler(&MainMenu::controlsExit),
                     handler(&MainMenu::controlsUpdate));

    machine.transitionAdd(kControls, kOptions, kEventBack);
    machine.stateAdd(kKeyboardMouse, kOptionsRoot, handler(&MainMenu::keyboardMouseEnter), {},
                     handler(&MainMenu::keyboardMouseUpdate));
    machine.transitionAdd(kKeyboardMouse, kOptions, kEventBack);
    machine.transitionAdd(kKeyboardMouse, kRemap, kEventRemap);
    machine.stateAdd(kRemap, kOptionsRoot, handler(&MainMenu::remapEnter), handler(&MainMenu::remapExit),
                     handler(&MainMenu::remapUpdate));
    machine.transitionAdd(kRemap, kKeyboardMouse, kEventBack);
    machine.stateAdd(kDisplay, kOptionsRoot, handler(&MainMenu::displayEnter), handler(&MainMenu::displayExit),
                     handler(&MainMenu::displayUpdate));
    machine.transitionAdd(kDisplay, kOptions, kEventBack);
    machine.stateAdd(kSound, kOptionsRoot, handler(&MainMenu::soundEnter), handler(&MainMenu::soundExit),
                     handler(&MainMenu::soundUpdate));
    machine.transitionAdd(kSound, kOptions, kEventBack);
    machine.stateAdd(kLanguage, kOptionsRoot, handler(&MainMenu::languageEnter), {},
                     handler(&MainMenu::languageUpdate));
    machine.transitionAdd(kLanguage, kOptions, kEventBack);
    machine.stateAdd(kCredits, kOptionsRoot, handler(&MainMenu::creditsEnter), handler(&MainMenu::creditsExit),
                     handler(&MainMenu::creditsUpdate));
    machine.transitionAdd(kCredits, kOptions, kEventBack);
    machine.stateAdd(kRewards, kOptionsRoot, handler(&MainMenu::rewardsEnter), {}, handler(&MainMenu::rewardsUpdate));
    machine.transitionAdd(kRewards, kOptions, kEventBack);

    // 0x101A7800 / 0x101A7890 / 0x101A7690: the start screen's idle movie (event 0x1D after 30 s,
    // docs/gameplay/flow/front_end.md); any input or its end posts 0x1E, back to the start screen
    machine.stateAdd(kAttract, kRoot, handler(&MainMenu::attractEnter), handler(&MainMenu::attractExit),
                     handler(&MainMenu::attractUpdate));
    machine.transitionAdd(kAttract, kStartScreen, kEventBackToStartScreen);

    // 0x101A38E0: the overlays' machine, started now. [I] Its screens (7: a lost pad's, 0x101AA5B0;
    // 8: 0x101AA9A0; 9: 0x101AA790) aren't mirrored: only a lost pad's event 0x19 reaches it
    // (overlayUpdate), with the menu's pad index (+0xC8), which stays -1 here (0x101AEB30)
    StateMachine& overlay = overlay_;
    overlay.stateAdd(kOverlayRoot, -1);
    overlay.stateAdd(kOverlayIdle, kOverlayRoot);
    overlay.stateAdd(kOverlayShown, kOverlayRoot);
    overlay.stateAdd(kOverlayScreen8, kOverlayShown);
    overlay.transitionAdd(kOverlayScreen8, kOverlayIdle, kOverlayEventDone);
    overlay.transitionAdd(kOverlayIdle, kOverlayScreen8, kOverlayEventScreen8);
    overlay.stateAdd(kOverlayLostPad, kOverlayShown);
    overlay.transitionAdd(kOverlayLostPad, kOverlayIdle, kOverlayEventDone);
    overlay.transitionAdd(kOverlayIdle, kOverlayLostPad, kOverlayEventLostPad);
    overlay.transitionAdd(kOverlayLostPad, kOverlayScreen8, kOverlayEventScreen8);
    overlay.stateAdd(kOverlayScreen9, kOverlayShown);
    overlay.transitionAdd(kOverlayScreen9, kOverlayIdle, kOverlayEventDone);
    overlay.transitionAdd(kOverlayIdle, kOverlayScreen9, kOverlayEventScreen9);
    overlay.transitionAdd(kOverlayScreen9, kOverlayScreen8, kOverlayEventScreen8);
    overlay.transitionAdd(kOverlayScreen9, kOverlayLostPad, kOverlayEventLostPad);
    overlay.start();
}

void MainMenu::reset(bool start) {
    // 0x101AFF50
    selection_ = 0;

    // (a right-to-left chain, as the original stores it)
    optionsSelection_ = pauseSelection_ = topSelection_ = 0;

    // The views manager's +0x8C: 4 cleared, 2 set (as DRCApplication::ready does), then its layout
    // (0x102DF440)
    if (ViewportManager* views = ViewportManager::instance()) {
        views->flags = (views->flags & ~kViewsCleared) | kViewsApplicationReady;
        views->layout();
    }

    stateToLoad_ = 0;  // DAT_1037B2E8, the null state
    mapToLoad_ = 0;
    developerList_ = false;  // +0xB4
    if (GameFlow* flow = GameFlow::instance()) {
        const GameManager* gameManager = GameManager::instance();
        flow->firePlayersSet(gameManager && !gameManager->hudGaugesShown() ? kFirePlayersVideo
                                                                           : kFirePlayersMenu);  // 0x101A0990
    }

    // (io::Interface vt+0x18 / +0x20 and the menu's controller, 0x102D90A0: [I] T122)
    resetting_ = !firstReset_;
    machine_.reset();
    if (start) machine_.start();
    if (!firstReset_)
        machine_.dispatch(kEventForward);
    else
        firstReset_ = false;
    resetting_ = false;

    // (the two movies' player objects, +0x214 / +0x218 vt+0x14: [I] not mirrored, FIRe's players are
    // the game flow's mask)
    menuEvent(kHudMenuPlayer, "displaySoloMultiScrollbarEvent", {"0"});
    menuEvent(kHudCommanderPlayer, "displaySoloMultiScrollbarDRCEvent", {"0"});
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
    menuEvent(kHudMenuPlayer, "displaySoloMultiScrollbarEvent", {"0"});
    menuEvent(kHudCommanderPlayer, "displaySoloMultiScrollbarDRCEvent", {"0"});
    menuEvent(kHudMenuPlayer, "hideEverythingEvent", {""});
    menuEvent(kHudCommanderPlayer, "hideEverythingEvent", {""});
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
    if (PlayerManager* playerManager = PlayerManager::instance()) playerManager->initializeEventSend();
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
    machine_.dispatch(kEventPause);
    menuEvent(kHudMenuPlayer, "displaySoloMultiScrollbarEvent", {"0"});
    menuEvent(kHudCommanderPlayer, "displaySoloMultiScrollbarDRCEvent", {"0"});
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
    OBJ* source = g_ai_EngineInterface->levelObjectGet(kStartScreenMusicObject);
    MDF* kit = source ? g_AIFunctionTable->OBJ_MDFGet(source, kSoundKitModifier, 0) : nullptr;
    if (!kit) return;
    if (on) {
        if (musicInstance_ != -1 && g_AIFunctionTable->SND_InstanceIsPlaying(musicInstance_)) return;
        musicInstance_ = g_AIFunctionTable->SND_Play(kit, kMusicItem, source, 0);
        return;
    }

    if (musicInstance_ != -1) g_AIFunctionTable->SND_InstanceStop(musicInstance_);
    musicInstance_ = -1;
    g_AIFunctionTable->SND_Stop(kit, kMusicItem, source, 0);
    g_AIFunctionTable->SND_Stop(kit, kMusicItemOnlineSkin, source, 0);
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
        const ai::AIFunctionTable& table = *g_AIFunctionTable;
        for (i64 world = 0; world < table.WOR_CountGet(); ++world)
            for (i64 index = 0; MDF* block = table.WOR_MDFGetByIndex(world, kRenderParameterClass, index); ++index)
                if (table.MDF_IDGet(block) == kFadeBlackId) table.MDF_ControlApplySet(block, 0);
    }

    // 0x101990B0 (the menu controller's): the movies' glyph set, sent before the prompt shows, so
    // that a pad connected and untouched has "Press <8>" drawn as the pad's button
    if (PlayerManager* playerManager = PlayerManager::instance()) playerManager->initializeEventSend();

    // The prompt: the menu bank's rank 0x9D ("Press <8> to start"; '<' becomes '4' when the pad's
    // buttons are swapped, never on PC)
    const std::string prompt = menuText(kStartPromptRank);
    menuEvent(kHudMenuPlayer, "displayStartScreenEvent", {"1", "0", prompt.c_str()});
    menuEvent(kHudCommanderPlayer, "displayStartScreenEvent", {"1", "0", prompt.c_str()});
    if (g_AIFunctionTable)
        g_AIFunctionTable->SND_InstanceParamSet(0, kMusicLayerParameter,
                                                kMusicLayerStartScreen);  // slib::ai vt+0x88(0, 0xA9, 0)

    // (+0xC4 = 0x80: the controller's; the first time (+0x9C) the error interface's or the tracking's
    // start: not mirrored)
    startScreenShown_ = true;
    musicSet(true);  // 0x101AF840(1)
}

void MainMenu::startScreenExit() {
    // 0x101AF180 (the controller's +0xC4: T122)
    menuEvent(kHudMenuPlayer, "displayStartScreenEvent", {"0"});
    menuEvent(kHudCommanderPlayer, "displayStartScreenEvent", {"0"});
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
    const i32 code = menuInputRead(&selection_, 0, &timer_, false, kInputAllDevices);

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
                    if (kAttractIdleTime <= idle_) machine_.post(kEventAttract);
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
        menuSound(kCueBack);
        menuEvent(kHudMenuPlayer, "resetSoloMultiEvent", {});  // 0x101AFA20
        menuEvent(kHudMenuPlayer, "displaySoloMultiScrollbarEvent", {"0"});
        menuEvent(kHudCommanderPlayer, "displaySoloMultiScrollbarDRCEvent", {"0"});
        machine_.post(kEventForward);
        popup_ = false;
    }
}

// --- The start screen's idle movie (6) ---

OBJ* MainMenu::attractObject() const {
    // 0x101A7800 / 0x101A7890 / 0x101A7690 each ask ai::EngineInterface vt+0x18 for the object the
    // universe's m_LoadingCine (+0x54, which a continue's loading screen plays too) names, the one
    // the level state's loads made
    const Universe* universe = Universe::instance();
    const u32 key = universe ? universe->loadingCine() : 0;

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
        object->reinit();  // vt+0xB0
        object->controlApplySet(true);  // vt+0x6C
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
    const PlayerManager* playerManager = PlayerManager::instance();
    const bool input = padsJustPressed(kPadStart) || padsJustPressed(kPadA) || padsJustPressed(kPadB) ||
                       padsJustPressed(kPadX) || padsJustPressed(kPadY) ||
                       (playerManager && playerManager->keySlotJustPressed() != -1);

    if (input) {
        if (object && instanceOf<ActivatorEvent>(object))
            if (MDF* interface = g_AIFunctionTable->WOR_MDFGetByID(kRenderParameterClass, kCinematicInterfaceId))
                g_AIFunctionTable->MDF_ControlApplySet(interface, 0);
    } else if (object) {
        if (!object->controlAppliedGet()) {
            object->controlApplySet(true);
            object->controlRenderSet(false);
            return;
        }

        const ActivatorEvent* activator = instanceOf<ActivatorEvent>(object);
        if (!activator || !activator->over()) return;
    }

    machine_.post(kEventBackToStartScreen);
}

void MainMenu::startPressed() {
    // 0x101AF1F0: cue 1; the 1 GB video card notice the first time (ai::EngineInterface vt+0x94
    // under 0x60000000 and HasEnteredMenuOnce clear: [I] the host's memory isn't asked, T124), else
    // the list reset and event 6. HasEnteredMenuOnce (universe +0x1121, the options' +0x51) set and
    // the global saved (0x101BCDE0) the first time
    menuSound(kCueStart);
    menuEvent(kHudMenuPlayer, "resetSoloMultiEvent", {});
    menuEvent(kHudMenuPlayer, "displaySoloMultiScrollbarEvent", {"0"});
    menuEvent(kHudCommanderPlayer, "displaySoloMultiScrollbarDRCEvent", {"0"});
    machine_.post(kEventForward);
    if (Universe* universe = Universe::instance())
        if (!universe->saves().optionBool("HasEnteredMenuOnce", false)) {
            universe->saves().optionBoolSet("HasEnteredMenuOnce", true);
            universe->saves().changed();
        }
}

void MainMenu::profileWaitEnter() {
    // 0x101AAC10
    timer_ = 0;
    profileTextShown_ = false;
}

void MainMenu::profileWaitExit() {
    // 0x101AAC30: the loading and saving screens hidden
    menuEvent(kHudMenuPlayer, "displayLoadingScreenEvent", {"0"});
    menuEvent(kSavingPlayer, "displaySavingScreenEvent", {"0"});
}

void MainMenu::profileWaitUpdate() {
    // 0x101AAB30: on with event 6 once the save manager has listed the slots (universe +0xFCB, its
    // +0xF27); else, after 0.5 s, the loading screen (0x101A4420 with the bank's file 7 rank 0x33)
    Universe* universe = Universe::instance();
    if (universe && universe->saves().listed()) {
        machine_.post(kEventForward);
        return;
    }

    if (!profileTextShown_ && timer_ > kProfileLoadingDelay) {
        profileTextShown_ = true;
        const PlayerManager* playerManager = PlayerManager::instance();
        const u32 bank = playerManager ? playerManager->localizationMenuBank() : 0;
        const std::string text =
            StringStruct::textOf(bank && g_ai_EngineInterface ? g_ai_EngineInterface->objectGet(bank) : nullptr,
                                 kLoadingTextFile, kProfileLoadingRank, 0);

        loadingScreenShow(false, text);  // 0x101A4420(0, text)
    }
}

// --- The top menu (0x17) ---

void MainMenu::topEnter() {
    // 0x101AE230: (FIRe vt+0x54(8): not in the interface here) the selection -1 (the saved one shown
    // at the first update), the player's name (+0xF4, 0x10009CF0: not mirrored), parameter 0xA9 at 1
    selection_ = -1;
    timer_ = 0;
    if (g_AIFunctionTable) g_AIFunctionTable->SND_InstanceParamSet(0, kMusicLayerParameter, kMusicLayerTop);
    quitPopup_ = false;
    topEntered_ = true;
}

void MainMenu::topExit() {
    // 0x101AE2B0: the lists hidden, the GamePad's info box (file 8 ranks 0x44..0x46 at 0x10336140,
    // each after "\n\n")
    menuEvent(kHudMenuPlayer, "displaySoloMultiEvent", {"0"});
    menuEvent(kHudCommanderPlayer, "displaySoloMultiDRCEvent", {"0"});
    const PlayerManager* playerManager = PlayerManager::instance();
    const u32 bank = playerManager ? playerManager->localizationMenuBank() : 0;
    OBJ* owner = bank && g_ai_EngineInterface ? g_ai_EngineInterface->objectGet(bank) : nullptr;
    std::string box;

    for (i32 rank : {kInfoBoxFirstRank, kInfoBoxSecondRank, kInfoBoxThirdRank})
        box += "\n\n" + StringStruct::textOf(owner, kInfoTextFile, rank, 0);
    menuEvent(kHudCommanderPlayer, "displayMultiInfoTextBoxDRCEvent", {"1", box.c_str()});
}

void MainMenu::topShow() {
    // 0x101ADC40: CAMPAIGN, (Uplay when UbiServices is up: [I] no UbiServices here, T128), OPTIONS,
    // (the developer's MAP LAUNCHER with the universe's +0x113A), QUIT
    MenuList list;
    list.add(kTopCampaignLabel, kActionCampaign, kTopCampaignDescription);
    // Ours (co-op, docs/after-finishing/coop.md 12.25, T548): CO-OP CAMPAIGN, the multiplayer action, when the host has a lobby
    if (CoopLink::lobby()) list.addText("CO-OP CAMPAIGN", kActionMultiplayer, "Play the Multiplayer game mode: up to four survivors, how long will you survive?");
    list.add(kOptionsLabel, kActionOptions, kOptionsDescription);
    if (const Universe* universe = Universe::instance(); universe && universe->mapLauncher())
        list.addText("MAP LAUNCHER", kActionMapLauncher, "");  // 0x10006380(L"MAP LAUNCHER", 4, 0), with +0x113A
    list.add(kTopQuitLabel, kActionQuit, kTopQuitDescription);
    list.show(selection_, 0, false, true);
    menuEvent(kHudCommanderPlayer, "displaySoloMultiDRCEvent", {"1", "0"});
    menuEvent(kHudMenuPlayer, "hideMultiplayerElementsEvent", {});
    menuEvent(kHudCommanderPlayer, "hideMultiplayerElementsDRCEvent", {});
}

void MainMenu::quitPopupShow() {
    const std::string title = menuText(kQuitPopupTitle), yes = menuText(kTextYes), no = menuText(kTextNo);
    menuPopupShow(title, yes, no, popupChoice_ ? 1 : 0, false);
    popupShown_ = true;
}

// topUpdate stays whole (100 lines): its two halves (the list, the exit popup) share the code's reads and returns.
void MainMenu::topUpdate() {
    // 0x101ADD70
    if (selection_ == -1) {
        selection_ = topSelection_;
        topShow();
    }

    // Ours (co-op, coop.md 12.29): back from a session that ended in game, its message on the co-op page (coopEnter)
    if (coop::Lobby* lobby = CoopLink::lobby(); lobby && lobby->state() == coop::LobbyState::Closed && !quitPopup_) {
        transitionQueue(kEventMultiplayer, kTransitionTime, selection_);
        if (OutgameManager* outgame = OutgameManager::instance())
            if (outgame->transition(0)) menuSound(kCueCameraTransition);
        return;
    }

    if (!quitPopup_) {
        const i32 code = menuInputRead(&selection_, menuListCount(), &timer_, false, kInputAllDevices);
        i32 transitionSelection = selection_;
        switch (code) {
            case kMenuConfirm:
            case kMenuStart:
                menuSound(kCueConfirm);
                topSelection_ = selection_;
                switch (menuListAction(selection_)) {
                    case kActionCampaign:  // CAMPAIGN: the save slots (event 6), the camera's transition 0 and cue 5
                        transitionQueue(kEventForward, kTransitionTime, selection_);
                        if (OutgameManager* outgame = OutgameManager::instance())
                            if (outgame->transition(0)) menuSound(kCueCameraTransition);
                        return;
                    case kActionOptions:  // OPTIONS: event 0xA, transition 3 (empty on PC)
                        transitionQueue(kEventOptions, kTransitionTime, selection_);
                        if (OutgameManager* outgame = OutgameManager::instance())
                            if (outgame->transition(3)) menuSound(kCueCameraTransition);
                        return;
                    case kActionQuit:  // QUIT: its popup on "No" (cue 2 again)
                        menuSound(kCueConfirm);
                        popupRow_ = selection_;
                        popupChoice_ = true;
                        quitPopupShow();
                        quitPopup_ = true;

                        return;

                    // the developer's MAP LAUNCHER (0x101ADD70: only with +0x113A): event 0xD, 0.7 s
                    case kActionMapLauncher: {
                        const Universe* universe = Universe::instance();
                        if (!universe || !universe->mapLauncher()) return;
                        transitionQueue(kEventMapLauncher, kTransitionTime, selection_);
                        return;
                    }
                    // Ours: CO-OP CAMPAIGN (T548): the multiplayer pages (event 0x1A), the campaign's camera transition [I]
                    case kActionMultiplayer:
                        transitionQueue(kEventMultiplayer, kTransitionTime, selection_);
                        if (OutgameManager* outgame = OutgameManager::instance())
                            if (outgame->transition(0)) menuSound(kCueCameraTransition);
                        return;
                    default:  // (2 Uplay: not in this list)
                        return;
                }
            case kMenuBack:  // back to the start screen (event 7)
                topSelection_ = 0;
                menuSound(kCueBack);
                transitionEvent_ = kEventBack;
                transitionSelection = -1;

                break;
            case kMenuDown:
            case kMenuUp:
            case kMenuStickDown:
            case kMenuStickUp:
                menuSound(kCueMove);
                topShow();
                return;
            default:
                return;
        }

        transitionTime_ = kTransitionTime;
        menuTransitionShow(transitionSelection);
        return;
    }

    // The exit popup: Yes quits (DisplayInterface vt+0x48), No or back closes it, the arrows toggle it
    const i32 code = menuInputRead(&selection_, menuListCount(), &timer_, false, kInputAllDevices);
    switch (code) {
        case kMenuConfirm:
        case kMenuStart:
            menuSound(kCueConfirm);
            if (!popupChoice_) {
                if (g_lynutils_DisplayInterface) g_lynutils_DisplayInterface->quit();
                return;
            }

            quitPopup_ = false;
            break;
        case kMenuBack:
            menuSound(kCueBack);
            quitPopup_ = false;
            break;
        case kMenuRight:
        case kMenuLeft:
        case kMenuStickRight:
        case kMenuStickLeft:
            popupChoice_ = !popupChoice_;
            menuSound(kCueMove);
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
    menuEvent(kHudMenuPlayer, "displayTitleEvent", {"1"});
    popup_ = false;
    popupChoice_ = true;
    pauseRedisplay_ = true;
}

void MainMenu::pauseExit() {
    // 0x101ACFF0: the popup, the GamePad's pause, the list and the title hidden
    menuPopupHide(false);
    popupShown_ = false;
    menuEvent(kHudCommanderPlayer, "displayPauseScreenEvent", {"0"});
    menuEvent(kHudMenuPlayer, "displaySoloMultiEvent", {"0"});
    menuEvent(kHudCommanderPlayer, "displaySoloMultiDRCEvent", {"0"});
    menuEvent(kHudMenuPlayer, "displayTitleEvent", {"0"});
}

void MainMenu::pauseShow() {
    // 0x101B03E0: RESUME, OPTIONS, (Uplay with UbiServices: T128), QUIT
    MenuList list;
    list.add(kPauseResumeLabel, kActionResume, kPauseResumeDescription);
    list.add(kPauseOptionsLabel, kActionOptions, kOptionsDescription);
    list.add(kPauseQuitLabel, kActionQuit, kPauseQuitDescription);
    list.show(selection_, 0, false, true);
    menuEvent(kHudCommanderPlayer, "displaySoloMultiDRCEvent", {"1", "1"});
    menuEvent(kHudMenuPlayer, "hideMultiplayerElementsEvent", {});
    menuEvent(kHudCommanderPlayer, "hideMultiplayerElementsDRCEvent", {});
}

void MainMenu::pausePopupShow() {
    const std::string title = menuText(kPauseQuitPopupTitle), yes = menuText(kTextYes), no = menuText(kTextNo);
    menuPopupShow(title, yes, no, popupChoice_ ? 1 : 0, false);
    popupShown_ = true;
}

void MainMenu::resume() {
    // 0x101AD5F0: the saved selections dropped, the transition frame, the game flow's event 0x13
    pauseSelection_ = 0;
    optionsSelection_ = 0;
    menuTransitionShow(selection_);
    if (GameFlow* flow = GameFlow::instance()) flow->post(kFlowEventResume);
}

// pauseUpdate stays whole (103 lines): one switch on the input code, with the popup's and the list's cases mixed.
void MainMenu::pauseUpdate() {
    // 0x101ACF40 -> 0x101AD630 (single player; 0x101AD0E0 is the multiplayer's), then the list sent
    // again when asked (+0x24C)
    const u32 count = popup_ ? 2 : menuListCount();
    const i32 code = menuInputRead(&selection_, count, &timer_, false, kInputAllDevices);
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

                menuSound(kCueConfirm);
                resume();
                break;
            }

            [[fallthrough]];
        case kMenuConfirm:
            menuSound(kCueConfirm);
            if (!popup_) {
                pauseSelection_ = selection_;
                switch (menuListAction(selection_)) {
                    case kActionOptions:
                        transitionQueue(kEventOptions, kTransitionTime, selection_);
                        break;
                    case kActionResume:
                        resume();
                        break;
                    case kActionQuit:  // QUIT: its popup on "No"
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
                menuEvent(kHudMenuPlayer, "displayTitleEvent", {"0"});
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
            menuSound(kCueBack);
            resume();
            break;
        case kMenuDown:
        case kMenuUp:
        case kMenuStickDown:
        case kMenuStickUp:
            if (!popup_) {
                menuSound(kCueMove);
                pauseRedisplay_ = true;
            }

            break;
        case kMenuRight:
        case kMenuLeft:
        case kMenuStickRight:
        case kMenuStickLeft:
            if (popup_) {
                popupChoice_ = !popupChoice_;
                menuSound(kCueMove);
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
    if (g_AIFunctionTable) g_AIFunctionTable->SND_InstanceParamSet(0, kMusicLayerParameter, kMusicLayerSlots);
}

void MainMenu::slotsRefreshEnter() {
    // 0x101ADC20: (0x101ACAD0, the slots' developer labels: not shown) the save manager's listing
    // asked (0x101BDDD0)
    if (Universe* universe = Universe::instance()) universe->saves().listRequest();
}

void MainMenu::slotsRefreshUpdate() {
    // 0x101ADBB0: on (event 6) once the save manager's listing is done (0x101BD1B0)
    Universe* universe = Universe::instance();
    if (universe && !universe->saves().listing()) machine_.post(kEventForward);
}

void MainMenu::continueLoadUpdate() {
    // 0x101AC6E0: once the profile is read (0x101BD160), a profile (0x101BCE10) and its resume state
    // (0x101BE240 -> +0xA8 / +0xAC): event 6 after the 0.7 s transition, else back (7)
    Universe* universe = Universe::instance();
    if (!universe || universe->saves().loadingProfile()) return;
    if (universe->saves().hasProfile()) {
        stateToLoad_ = universe->saves().resumeWog();
        mapToLoad_ = universe->saves().resumeMapId();
        if (stateToLoad_ != 0) {
            transitionQueue(kEventForward, kTransitionTime, selection_);
            return;
        }
    }

    machine_.post(kEventBack);
}

void MainMenu::slotEraseUpdate() {
    // 0x101AA460: once the save manager is idle (0x101BD0A0): 6 when the slot is empty, else 7
    Universe* universe = Universe::instance();
    if (!universe || universe->saves().erasing()) return;
    machine_.post(universe->saves().slotInfo(u32(selection_)).present ? kEventBack : kEventForward);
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
        if (count > kScrollLastStart && count - kScrollLastStart > start && start + kScrollFollow <= selection) {
            start = selection < count - 1 ? selection - kScrollBehind : count - kScrollLastStart;
            launcherStart_ = start;
        }
    } else if (selection == 0) {
        launcherStart_ = start = 0;
    } else {
        launcherStart_ = start = selection - 1;
    }

    std::array<std::string, kEventStringCount> strings{};
    strings[0] = "1";  // the list is shown
    strings[kStringSelectedRow] = std::to_string(i32(selection - start) + 1);
    strings[2] = "0";
    strings[3] = "0";
    strings[4] = "0";  // 0x102DC9D0(0): the online (Uplay) menu skin
    for (u32 j = 0; j < kVisibleRows; ++j)
        if (start + j < count) strings[kStringFirstRow + j] = list[start + j].name;  // "%s" (0x10319798)
    strings[kStringFirstButton] = "4";  // the footer's first button: style 4
    strings[kStringFirstButton + 1] = "Previous";
    strings[kStringFirstButton + 2] = "5";  // the second button: style 5
    strings[kStringFirstButton + 3] = "Load";
    strings[kStringFirstButton + 4] = "10";  // the third button: style 10, no label
    strings[kStringFirstButton + 5] = "";
    strings[kStringFirstButton + 6] = "0";
    std::array<const char*, kEventStringCount> arguments{};
    for (size_t j = 0; j < strings.size(); ++j) arguments[j] = strings[j].c_str();
    if (g_FIRe_FIRe_Interface)
        g_FIRe_FIRe_Interface->eventCall(kHudMenuPlayer, "displaySoloMultiEvent", kEventStringCount, arguments.data());
    menuEvent(kHudCommanderPlayer, "displaySoloMultiDRCEvent", {"1", "0"});
    menuEvent(kHudMenuPlayer, "hideMultiplayerElementsEvent", {});
    menuEvent(kHudCommanderPlayer, "hideMultiplayerElementsDRCEvent", {});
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
    const i32 code = menuInputRead(&selection_, u32(count), &timer_, false, kInputAllDevices);
    switch (code) {
        case kMenuConfirm:
        case kMenuStart: {
            menuSound(kCueConfirm);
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
            machine_.post(kEventForward);  // -> 0x1D, a game chosen

            break;
        }
        case kMenuBack:
            // The top menu again after the transition (event 7, 0.7 s), its frame shown (0x101AFAD0(-1))
            menuSound(kCueBack);
            transitionQueue(kEventBack, kTransitionTime, -1);
            break;
        case kMenuDown:
        case kMenuUp:
        case kMenuStickDown:
        case kMenuStickUp:
            menuSound(kCueMove);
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
    Universe* universe = Universe::instance();
    if (!(universe && (universe->gameFlow().flags() & GameFlow::kFlagMultiplayer)))
        menuEvent(kHudMenuPlayer, "displayLoadingScreenEvent", {"1", "0", text.c_str(), full ? "1" : "0"});
    menuEvent(kSavingPlayer, "displaySavingScreenEvent", {"0"});
}

void MainMenu::savingScreenShow(bool paused, const std::string& text) {
    // 0x101A48B0: with the saving movie running (FIRe vt+0x34(9)) its screen and the loading screen
    // hidden; without it, the text on the loading screen
    FIRe::FIRe_Interface* fire = g_FIRe_FIRe_Interface;
    if (fire && fire->movieRunGet(kSavingPlayer)) {
        menuEvent(kSavingPlayer, "displaySavingScreenEvent", {"1", text.c_str(), paused ? "1" : "0"});
        menuEvent(kHudMenuPlayer, "displayLoadingScreenEvent", {"0"});
    } else {
        menuEvent(kHudMenuPlayer, "displayLoadingScreenEvent", {"1", "0", text.c_str(), paused ? "1" : "0"});
    }
}

void MainMenu::loadingScreensHide() {
    // 0x101A6BC0
    menuEvent(kHudMenuPlayer, "displayLoadingScreenEvent", {"0"});
    menuEvent(kSavingPlayer, "displaySavingScreenEvent", {"0"});
}

}  // namespace Rabbids
