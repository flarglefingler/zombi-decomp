#include <cstdio>
#include <vector>
#include <string>

#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/Menus/debug_text.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/Loading/LoadingManager.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/UserInterface/Hud/Hud.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Puppet/Outfits/CharactersCyclingManager.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/DRCManager.h"
#include "Rabbids/Entity/EntityManager.h"
#include "Rabbids/Managers/GameManager.h"
#include "Rabbids/Flow/LevelManager.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"
#include "Rabbids/Player/PlayableActor/PlayableActor.h"
#include "Rabbids/Library/MsvcRuntime.h"
#include "Rabbids/Effects/SFXManager.h"
#include "Rabbids/UserInterface/Menus/MainMenu/menu_list.h"
#include "Rabbids/UserInterface/Menus/MainMenu/menu_input.h"
#include "Rabbids/UserInterface/Hud/fire_manager.h"
#include "Rabbids/UserInterface/StringStruct.h"

// GameFlowSession (source): see the parts below.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   GameFlowSession.cpp            (no class of its own)
//   game_flow_credits.cpp          (no class of its own)
//   game_flow_ending.cpp           (no class of its own)
//   game_flow_front.cpp            (no class of its own)

namespace Rabbids {

// The game flow's states of a single-player session (docs/gameplay/flow/campaign.md 2): the direct
// start (0x11), the loading (0xD, its end 0xF), the set-up (0x10), the start (0x13) and play (0x14),
// under the session's set-up (0xC) and the session (0x12).
namespace {
LoadingManager* loadingManager() {
    Universe* u = Universe::instance();
    return u ? &u->loading() : nullptr;
}

SaveManager* saveManager() {
    Universe* u = Universe::instance();
    return u ? &u->saves() : nullptr;
}
}  // namespace

void GameFlow::sessionSetUpEnter() {
    // 0x1019E490
    flags_ |= kFlagSessionSetUp;
    sessionReset();  // 0x1019CA30
}

void GameFlow::sessionSetUpExit() {
    // 0x1019E4A0
    flags_ &= ~kFlagSessionSetUp;
}

void GameFlow::sessionReset() {
    // 0x1019CA30: +0xD4 = 0, the rebirth state (+0xBC, 0x1001D840; +0xB4) cleared, +0x14 = 0, the
    // rule 0x6F, the death's triggers (+0xE8, 0x80 bytes each, their vt+0) destroyed
    priority_ = 0;
    rebirthMapId_ = 0;
    rebirthStates_ = {};
    deathTriggers_.clear();
    lifeEnded_ = false;
    rule_ = 0x6F;
}

void GameFlow::directStartEnter() {
    // 0x1019CF30
    firePlayersOff();  // 0x1019F8E0

    // (the save manager's event 6, 0x101BCAC0: [I] its machine isn't made)
    if (SaveManager* sm = saveManager(); sm && !sm->hasProfile()) sm->newGame(0);  // 0x101BCE10, 0x101BB750

    // The main menu's reset, not started (0x101AFF50(0) on +0xCC: its players 0x240 or 0x180 on, its
    // first reset spent, so that a return to the menu opens its top list), then its close (0x101A6B30)
    mainMenu_.reset(false);
    mainMenu_.close();
    if (PlayerManager* pm = PlayerManager::instance()) pm->playersRemove();  // 0x102DC5B0
    playersMake();  // 0x1019CDE0
}

void GameFlow::playersMake() {
    // 0x1019CDE0: single player (+0x84 bit 6 clear): +0x84 & ~0x1000, the controller's pad
    // (0x10196F80(1): io::Interface vt+0x20, the Xbox pad's index, -1 without a pad) and player 0 on
    // it, type 1 with the flag that becomes the game player's +0x25 (0x102DC630(0, pad, 1, 1)). (The
    // multiplayer's two players and DAT_10395FE4's +0x8C / 0x102DF440: [I] not mirrored)
    flags_ &= ~0x1000u;
    const i32 pad = g_io_Interface ? g_io_Interface->xboxPadIndex() : -1;
    if (PlayerManager* pm = PlayerManager::instance()) pm->playerAdd(0, pad, 1, true);
}

void GameFlow::directStartUpdate() {
    // 0x1019CEC0: the loaded state (loading::Interface vt+0x20(0)) to load, +0xD8/+0xD9 cleared and
    // +0xDC (the mode) 0, the map (+0xA8) the null one, event 9 dispatched (-> 0xD), the dialogues
    // ended (0x10298CC0: their subtitles, voice and cinematic line), +0xD8 put back after it
    const bool d8 = loadFlagD8_;
    stateToLoad_ = g_loading_Interface ? g_loading_Interface->stateGet(0) : 0;
    loadFlagD8_ = loadFlagD9_ = false;

    // The tools' no-menu boot enters the direct-start state even for a saved slot. A real
    // continue arrives here through the menu with mode 1, or 2 for a new reborn character.
    const SaveManager* sm = saveManager();
    mode_ = sm && sm->continued() ? (sm->continuedRebirth() ? 2 : 1) : 0;
    mapId_ = 0;  // (0x102FE270 with the null EnumRef)
    dispatch(9);
    if (DialogManager* dialogs = DialogManager::instance()) dialogs->cineEnd();  // 0x10298CC0
    loadFlagD8_ = d8;
}

void GameFlow::loadingEnter() {
    // 0x1019E040: +0x84 | 0x100, +0xD9 = 0, the world paused now (WOR_PauseApply(0, 0, 1, 0)), (the
    // async downloads' 0x102EDAB0 with the map, [I] not mirrored), +0 and +1 cleared, the state
    // preloaded with mode 3 (0x101B23C0)
    flags_ |= kFlagLoading;
    loadFlagD9_ = false;
    g_AIFunctionTable->WOR_PauseApply(0, 0, 1, 0);
    loadRequested_ = loaded_ = false;
    if (LoadingManager* lm = loadingManager()) lm->preload(stateToLoad_, 3);
}

void GameFlow::loadingExit() {
    // 0x1019E0B0: the world unpaused (now when +0xD8), +0x84 & ~0x100
    g_AIFunctionTable->WOR_UnPauseApply(0, 0, loadFlagD8_ ? 1 : 0, 0);
    flags_ &= ~kFlagLoading;
}

void GameFlow::loadingUpdate() {
    // 0x1019DB90
    LoadingManager* lm = loadingManager();
    if (!lm) return;
    const bool ready = lm->isPreloaded(stateToLoad_) || lm->isLoaded(stateToLoad_);

    // (DAT_10396B34's +0x44, rabbids::AsyncDownloadManager's pending downloads: [I] that manager isn't
    // loaded here, so none)
    const bool downloadsIdle = true;
    if (!loadRequested_) {
        if (ready && downloadsIdle) {
            // The session's kits, the loader's request after the state (docs/gameplay/flow/streaming.md 4;
            // the tools load the kits' objects themselves, docs/deviations.md T10):
            std::vector<u32> kits;
            SaveManager* sm = saveManager();
            const PlayerManager* pm = PlayerManager::instance();
            const CharactersCyclingManager* ccm = CharactersCyclingManager::instance();

            // the player character's: the player manager's m_WogList entry of the profile's family
            // (0x102DB6C0), else the profile's family set to 0xC (0x101BE890) and that one's
            const u32 casual = pm ? pm->wogOf(0xC) : 0;
            u32 character = pm && sm ? pm->wogOf(sm->family()) : 0;
            if (character == 0) {
                if (sm) sm->familySet(0xC);
                character = casual;
            }

            kits.push_back(character);

            // the survivor's voice: one step of the generator always, the profile's voice set to it % 3
            // when it has none (0x101BE880); the characters manager's voice kit of the profile's kind
            // (0x102BD260), else the man's: the fallback sets the profile's family to 0xC, not its kind
            // (known-bugs #108)
            const u32 r = g_zd_Random.step();
            if (sm && sm->voice() == -1) sm->voiceSet(i32(r % 3));
            const i32 voiceIndex = sm ? sm->voice() : -1;
            const u32 male = ccm ? ccm->soundBankWog(1, voiceIndex) : 0;
            u32 voice = ccm && sm ? ccm->soundBankWog(sm->kind(), voiceIndex) : 0;

            if (voice == 0) {
                if (sm) sm->familySet(0xC);
                voice = male;
            }

            kits.push_back(voice);

            // 0x1019DB90 -> 0x101BCD00: the former survivor needs its own
            // character group when its record belongs to this map. The new
            // survivor's kit need not contain that outfit's templates.
            if (const auto* record = sm ? sm->lastZombieForMap(mapId_) : nullptr) {
                const reflx::View dna({}, &record->dna, {}, nullptr);
                const i32 family =
                    dna.structField("m_SpawnData").structField("m_Family").i32Field("m_value").value_or(0);
                u32 oldCharacter = pm ? pm->wogOf(family) : 0;

                if (!oldCharacter) {
                    sm->lastZombieFamilySet(0xC, 0x38D018F8);  // 0x101BE8A0
                    oldCharacter = casual;
                }

                kits.push_back(oldCharacter);
            }

            // The multiplayer AI manager's +0x98 list remains outside this
            // single-player host (T88).
            {
                FlowEvent e{FlowEvent::kNote};
                std::snprintf(e.text, sizeof(e.text),
                              "loading: the session's kits %08X %08X (the voice kit's index %d)", kits[0], kits[1],
                              voiceIndex);
                flowLogAdd(e);
            }

            lm->kitsSet(kits);                     // 0x101B24A0
            lm->request(stateToLoad_, 3, true);    // 0x101B2310(state, 3, 1)
            loadRequested_ = true;
        } else if (!lm->isWantedPreload(stateToLoad_) && !lm->isWantedLoad(stateToLoad_) &&
                   !lm->isLoaded(stateToLoad_)) {
            lm->preload(stateToLoad_, 3);  // 0x101B23C0
        }

        return;
    }

    if (!loaded_) {
        const bool idle = ready && lm->idle();  // 0x101B1E30
        const SaveManager* sm = saveManager();
        if (idle && downloadsIdle && !(sm && sm->busy())) loaded_ = true;  // 0x101BD0E0
    }
}

void GameFlow::displayFlagsSet(bool loading) {
    // The loading texts' flags as 0x1019DAE0 (loading true) and 0x1019DB40 (false) set them
    if (loading) {
        displayDirty_ = displayDirty_ || !(display18_ && !display20_ && !display19_);
        display18_ = true;
        display19_ = false;
        display1B_ = display20_;
        display20_ = false;
    } else {
        displayDirty_ = displayDirty_ || display18_ || display20_ || display19_;
        display18_ = display19_ = false;
        display1B_ = display20_;
        display20_ = false;
    }
}

void GameFlow::loadingEndEnter() {
    // 0x1019DAE0: the players 0x3C0 (the loading screens'), +8 = 0, +4 = TIME, the texts' flags
    firePlayersSet(0x3C0);
    loadingEndShown_ = false;
    loadingEndTime_ = g_AIFunctionTable->TIME_Get();
    displayFlagsSet(true);
}

void GameFlow::loadingEndExit() {
    // 0x1019DB40: the main menu's close (0x101A6B30, [I] not made), the texts' flags
    displayFlagsSet(false);
}

void GameFlow::loadingEndUpdate() {
    // 0x1019DA00: 1.5 s after the enter the texts' flags once (+8); "LOADING..." with the developer
    // text printer (DAT_10397C88 vt+0x18, ZD_DEBUG=menu); once loaded (+1): the save's restore (0x101BE4F0),
    // event 0xA posted, WOR_Reinit
    if (!loadingEndShown_ && g_AIFunctionTable->TIME_Elapsed(loadingEndTime_, 1.5f)) {
        displayDirty_ = displayDirty_ || !(display18_ && display20_ && !display19_);
        display18_ = true;
        display19_ = false;
        display1B_ = !display20_;
        display20_ = true;
        loadingEndShown_ = true;
    }

    DebugText::print(0.5f, 0.05f, 0xFFFFFFFF, "LOADING...");
    if (loaded_) {
        if (SaveManager* sm = saveManager()) sm->restore();
        post(0xA);
        g_AIFunctionTable->WOR_Reinit();
    }
}

void GameFlow::setUpEnter() {
    // 0x1019E370: the rebirth rule: 4 for the post-credits M17 (mode 7), 0x44 in Survival
    // (0x101BD280); the player manager's +0x10FC list emptied (0x10299270, [I] not mirrored); each
    // active player (0x102DB580) its actor (0x102D93A0), then the HUD's +0xDD from its +0x25 (1 for
    // the single player: the HUD's init then makes its GamePad part, which hosts HUD_COMMANDER, and
    // its start puts FIRe's players 1, 2 and 5 on the GamePad's display); the HUD's init
    // (0x1012F690); the multiplayer's 0x101A4A00; the timer (+0x10) 0
    if (mode_ == 7)
        rule_ = 4;
    else if (SaveManager* sm = saveManager(); sm && sm->survivorMode())
        rule_ = 0x44;
    if (PlayerManager* pm = PlayerManager::instance())
        if (pm->playersReady()) {
            pm->playerSpawn(0);
            if (SaveManager* sm = saveManager()) sm->playerApply();  // 0x101BE380 after the actor's creation
            if (PlayableActor* actor = pm->actor()) actor->hudNewActor(); // T80(3): fresh actor's gauge cache
            if (const Player* p = pm->slot(0))
                if (Hud* hud = gameHud()) hud->drcHudSet(p->drc);
        }
    if (Hud* hud = gameHud()) hud->init();
    setUpTime_ = 0;
}

void GameFlow::setUpExit() {
    // 0x1019E470: in multiplayer the main menu's close (0x101A6B30)
}

void GameFlow::setUpUpdate(f32) {
    // 0x1019E2A0: the timer with TIME's dt; event 0xB once the players are made (0x102DC390) and the
    // entity manager has nothing to make (0x102A6EB0: its +0x38), or a second has passed. (The
    // multiplayer's pad test: not mirrored)
    setUpTime_ += g_AIFunctionTable->TIME_GetDT();
    const PlayerManager* pm = PlayerManager::instance();
    const EntityManager* em = EntityManager::instance();
    if (!pm || !pm->playersReady()) return;
    if (em && em->busy() && setUpTime_ <= 1.0f) return;
    post(0xB);
}

void GameFlow::inSessionEnter() {
    // 0x1019D1A0: +0x84 & ~0x28 | 1, +0x14 = 0
    flags_ = (flags_ & ~0x28u) | 1u;
    lifeEnded_ = false;
}

void GameFlow::inSessionExit() {
    // 0x1019D1C0: +0x84 & ~0x29; (in multiplayer the second player's... ; the zombie-friend
    // manager's 0x102CCE90, the DRC manager's application 0xB (0x101E8260), the player manager's
    // 0x102DC140 and +0x111C: [I] not mirrored)
    flags_ &= ~0x29u;
}

void GameFlow::startEnter() {
    // 0x1019D320: each active player placed at the level manager's player spawn (0x100DF660: +0x94,
    // the commander's +0x9C for a player of state 1; its object's matrix, vt+0x3C, else the identity
    // DAT_1035C090) offset along its X axis by the player's rank (0x102DC6D0); a player 0 of state 0
    // takes the main menu's profile name (+0xCC +0xF4, [I] no menu); the AI manager's +0x60's +0x290
    // = 1 ([I] not loaded). (The multiplayer's camera and behaviour: not mirrored.) With the SFX
    // manager, in multiplayer or a load's mode other than 0, a fade in from black over 2 s
    // (0x1028E960({1, 2.0, black, -1}))
    PlayerManager* pm = PlayerManager::instance();
    if (pm && pm->playersReady()) {
        const LevelManager* lm = LevelManager::instance();
        OBJ* spawn = lm ? lm->spawn(0) : nullptr;
        Gear::Mat4 m = Gear::Mat4::identity();

        if (spawn) spawn->matrixGetM44(&m);

        // (rank 0: no offset)
        pm->playerPlace(0, m);
    }

    if (SFXManager* sfx = SFXManager::instance(); sfx && ((flags_ & kFlagMultiplayer) || mode_ != 0))
        sfx->fade({1, 2.0f, 0, -1});
}

void GameFlow::startUpdate() {
    // 0x1019D310: event 0xC
    post(0xC);
}

void GameFlow::playEnter() {
    // 0x1019F280: +0x84 | 0x20; from the start (event 0xC) with no game manager or its HUD's gauges
    // shown (0x10288C10) the players 0x3F7; single player (the players' count < 2, bit 6 clear): the
    // HUD's start (0x1012CF70)
    flags_ |= kFlagInPlay;
    const GameManager* gm = GameManager::instance();
    if (machine_.event() == 0xC && (!gm || gm->hudGaugesShown())) firePlayersSet(0x3F7);
    if (Hud* hud = gameHud()) hud->start();
}

void GameFlow::playUpdate(f32 dt) {
    // 0x1019EFF0: the HUD's update (with the game manager's HUD, +0x508), then the menu's overlays
    // (0x101B0190, every play frame); the mouse as game player 0's controller's touch
    // (0x10199460, below). Single player, with the player manager's gate 0x10288D00 (no
    // cinematic locking the players or the inputs, none playing): keyboard action slot 0 (0x100015C0) or a pad's
    // Start (0x101A13A0(0x200)), each counting only with the GamePad manager's gate (0x102AA5C0, the AI manager's
    // +0x5C: DRCManager::pauseMayCome); with neither, the pause still comes while the application isn't
    // active (ai::EngineInterface vt+0x7C false: the window lost its focus); the pause (event 0xD) is
    // posted unless the menu shows an overlay (0x101A6C90). (A pad's Start also resets the DRC manager's
    // views, 0x102AF850, and sets +0x120 when the gate is false after it: 0x102AF850 acts only on the sniper's
    // application, whose group 0 has the gate false before it, so neither is reached.)
    if (Hud* hud = gameHud()) hud->update(dt);
    mainMenu_.overlayUpdate(dt);

    // Game player 0's controller (the players list's +0x10C8, its +0x34) given the mouse as the
    // touch (0x10199460): the pointer's position (io::Interface vt+0xB8), the left button just
    // pressed (vt+0xB0(1): 0), else just released (vt+0xB4(1): 1), else 8
    if (PlayerManager* pm = PlayerManager::instance(); pm && g_io_Interface)
        if (Player* p = pm->player(0); p && p->controller) {
            Gear::Vec3 at{};
            g_io_Interface->mousePosition(&at);
            const i32 event = g_io_Interface->mouseJustPressed(1) ? 0 : g_io_Interface->mouseJustReleased(1) ? 1 : 8;

            p->controller->touchMouse(at.x, at.y, event);
        }
    if (flags_ & kFlagMultiplayer) return;
    if (const PlayerManager* pm = PlayerManager::instance(); pm && !pm->cinematicAllowsPause()) return;
    const DRCManager* drc = DRCManager::instance();
    const bool gate = !drc || drc->pauseMayCome();
    const bool keyboard = slotKeyJustPressed(0, false) && gate;
    bool pad = false;

    if (g_io_Interface)
        for (i32 i = 0; i < 7; ++i)  // io::Interface vt+0xC: 7 pads
            pad = pad || (g_io_Interface->padExists(i) && g_io_Interface->padInUse(i) &&
                          g_io_Interface->padJustPressed(i, 0x200));
    pad = pad && gate;
    if (!pad && !keyboard && (!g_ai_EngineInterface || g_ai_EngineInterface->applicationActive())) return;
    if (!mainMenu_.overlayShown()) post(0xD);
}

void GameFlow::pauseEnter() {
    // 0x1019EF20 -> 0x101A0290, 0x101A46A0: save the FIRe mask, show menu players 7/8, set the pause
    // flag, pause world level 0 and enter the menu's state 0x1F. (With +0x120, a pad's pause, the
    // player manager's DRC views: not mirrored.)
    pauseFirePlayers_ = firePlayers_;
    firePlayersSet(0x180);
    if (GameManager* game = GameManager::instance()) {
        // 0x101A0290: the one-shot pause sound, then the tracked bed when
        // no other tracked sound from this bank is still playing.
        SoundKitPlayer& sounds = game->ingameMenuSounds();
        sounds.playItem(5, false, nullptr, 0, false, i64(0xFFFFFFFFu));
        if (!soundListPlaying(sounds.tracked())) sounds.playItem(10, true, nullptr, 0, false, i64(0xFFFFFFFFu));
    }

    // 0x101A0290: the pause flag (+0x84 bit 4: DialogManager's update stops, 0x102992D0), the
    // display texts' dirty flag (+0x1F), +0x11E cleared (+0x8C, +0xF5: not mirrored), the world paused
    flagsSet(kFlagPaused, true);
    displayDirty_ = true;
    pauseQuit_ = false;  // +0x11E
    g_AIFunctionTable->WOR_PauseApply(0, 0, 1, 0);
    mainMenu_.pauseReset();  // 0x101A46A0
}

void GameFlow::pauseExit() {
    // 0x1019EF80 -> 0x101A0370 restores the earlier FIRe mask, clears the pause flag (+0x84 bit 4),
    // stops the tracked bed, closes the menu (0x101B0160: its machine's reset hides the pause list,
    // 0x101ACFF0) unless the pause quits to the menu (+0x11E), and unpauses world level 0
    firePlayersSet(pauseFirePlayers_);
    flagsSet(kFlagPaused, false);
    displayDirty_ = true;
    if (GameManager* game = GameManager::instance()) game->ingameMenuSounds().trackedStop();
    if (!pauseQuit_) mainMenu_.sessionExit();
    g_AIFunctionTable->WOR_UnPauseApply(0, 0, 0, 0);
}

void GameFlow::pauseUpdate(f32 dt) {
    // 0x1019EEE0: the menu's update (0x101B0230; its resume posts 0x13, its quit 0x14) and its
    // overlays (0x101B0190)
    mainMenu_.update(dt);
    mainMenu_.overlayUpdate(dt);
}

void GameFlow::frontEndLoadEnter() {
    // 0x1019F710: the loading flag (+0x84 bit 8), the loading texts' flags (+0x18 on, +0x19 off, +0x1B
    // the change of +0x20, +0x20 on; +0x1F when any changes), the world's pause asked at the frame's
    // end then at once, the outgame WOG requested (mode 1: the session's area unloaded) and the
    // dialogues ended (0x10298CC0: their subtitles, voice and cinematic)
    flags_ |= kFlagLoading;
    displayDirty_ = displayDirty_ || !(display18_ && display20_ && !display19_);
    display18_ = true;
    display19_ = false;
    display1B_ = !display20_;
    display20_ = true;
    g_AIFunctionTable->WOR_PauseApply(0, 0, 0, 0);
    g_AIFunctionTable->WOR_PauseApply(0, 0, 1, 0);
    if (LoadingManager* lm = loadingManager()) lm->request(lm->outgameWog(), 1, false);
    if (DialogManager* dm = DialogManager::instance()) dm->cineEnd();
}

void GameFlow::frontEndLoadUpdate() {
    // 0x1019D6A0 -> 0x1019F950: leave only after the outgame state and
    // pending profile operations finish; until then "LOADING OUTGAME MAP..." with the developer text printer
    Universe* u = Universe::instance();
    if (u && u->loading().isLoaded(u->loading().outgameWog()) && !u->saves().busy()) {
        post(7);
        return;
    }

    DebugText::print(0.5f, 0.05f, 0xFFFFFFFF, "LOADING OUTGAME MAP...");
}

void GameFlow::frontEndLoadExit() {
    // 0x1019F7F0: the loading texts' flags off (+0x18, +0x19, +0x20; +0x1B the change of +0x20), the
    // menu closed (0x101A6B30), the game manager's HUD reset (0x1012DAD0, with the managers),
    // the world unpaused, the loading flag cleared and every FIRe player off (0x1019F8E0): the main menu's
    // reset turns its own on (0x101AFF50)
    displayDirty_ = displayDirty_ || display18_ || display20_ || display19_;
    display18_ = display19_ = false;
    display1B_ = display20_;
    display20_ = false;
    mainMenu_.close();
    if (Hud* hud = gameHud()) hud->reset();
    g_AIFunctionTable->WOR_UnPauseApply(0, 0, 0, 0);
    flags_ &= ~kFlagLoading;
    firePlayersOff();
}

// Campaign credits and the ending's M17 handoff (0x1019E6B0 / 0x1019E7F0 / 0x1019E560).
void GameFlow::launchCredits() {
    // 0x10020F00, called by the ending cinematic's Exec_LaunchCredits.
    flags_ |= 0x8000;
    post(0x1B);
}

void GameFlow::creditsEnter() {
    // 0x1019E6B0: the same shipped presentation as menu credits, with the world paused.
    const SaveManager& saves = Universe::instance()->saves();
    const i32 language = saves.running().languageText;
    const char* japanese = language == 0x1A || language == 7 ? "1" : "0";

    creditsEnding_ = false;
    creditsFinished_ = 0;
    creditsTime_ = 0;
    menuEvent(7, "displayCreditsEvent", {"1", japanese, "0"});
    const std::string title = menuText(0x52);
    menuEvent(8, "displayCreditsEvent", {"1", "4", title.c_str(), japanese, "7500"});
    mainMenu_.creditsMusicSet(true);
    g_AIFunctionTable->WOR_PauseApply(0, 0, 1, 0);
}

void GameFlow::creditsExit() {
    // 0x1019E7F0
    menuEvent(8, "displayCreditsEvent", {"0"});
    menuEvent(7, "displayCreditsEvent", {"0"});
    mainMenu_.creditsMusicSet(false);
    g_AIFunctionTable->WOR_UnPauseApply(0, 0, 0, 0);
}

void GameFlow::creditsUpdate(f32 dt) {
    // 0x1019E560: completion consumes a one-shot FIRe command. The countdown subtracts
    // GameFlow's existing +0x94 clock, not dt or a new credits clock.
    if (FireManager* fire = FireManager::instance())
        if (fire->commandGet("CreditsFinished") != 0) ++creditsFinished_;
    if (creditsFinished_ == 1) {
        creditsEnding_ = true;
        creditsFinished_ = 0;
        creditsTime_ = 500;
    }

    bool done = creditsEnding_ && creditsTime_ <= 0;
    if (creditsEnding_ && creditsTime_ > 0) creditsTime_ -= clock_;
    bool confirm = slotKeyJustPressed(0x65, false) || slotKeyJustPressed(0x63, false);
    if (g_io_Interface)
        for (i32 pad = 0; pad < 4; ++pad)
            confirm = confirm || (g_io_Interface->padExists(pad) && g_io_Interface->padInUse(pad) &&
                                  g_io_Interface->padJustPressed(pad, 1));
    if (done || confirm) {
        if (!(flags_ & 0x8000))
            quitToMenu();
        else {
            flags_ &= ~0x8000u;
            Universe::instance()->saves().snapshot();
            levelChange(0xADD19E04, 10, 7, true);
            if (DialogManager* dialog = DialogManager::instance()) dialog->cineEnd();  // 0x10298CC0
        }
    }

    mainMenu_.overlayUpdate(dt);  // 0x101B0190
}

// The campaign's last step: the two M17 ending cinematics' stop lists run Exec_SaveAndGoToMainMenu
// (sharedLib::TriggerExec 0x1001BBB0 -> 0x10022080).
void GameFlow::saveAndGoToMainMenu() {
    // 0x10022080. Only when no life has ended (GF+0x14): rule 4's death in the post-credits M17 already
    // took the snapshot, marked the profile over and asked for the save (0x101A03E0: the snapshot, then
    // 0x101BFB60(1) without rule bit 0, then bit 2's 0x101BE7D0), and the death video's stop list comes here.
    if (!lifeEnded_) {
        SaveManager& saves = Universe::instance()->saves();
        saves.snapshot();            // 0x101C0020
        saves.gameOverMark();        // 0x101BFB60(0): the profile's gameover flag, no death counted
        saves.requestProfileSave();  // 0x101BE7D0: the counter at +0xEC8, serviced by the save manager
        // Then, for the local players that have an actor (0x102DB660), the online statistics
        // (0x1019A960(1) unless the profile is Easy, 0x1019A780(1): its body, 0x1000FC80, is a bare
        // return). 0x1019A960 only acts while the UbiServices session is connected (DAT_10396E44 +0x34
        // == 1), which this host doesn't provide: T128.
    }

    quitToMenu();  // 0x101A0760: event 0x14, so state 0x1E loads the front end
}

// The outgame front end's start screen and menu. The screen is the shipped
// HUD_MENU FIRe movie, driven by the DLL's displayStartScreenEvent.
void GameFlow::startScreenEnter() {
    // 0x1019F530 -> 0x101AFF50(0): the menu reset without starting it (on PC with no game manager at
    // the outgame state, player mask 0x180, the two menu displays). The boot reaches this state only
    // when the save manager's machine isn't in its state 6 (0x1019F660); the PC's start screen is
    // otherwise the menu's own (state 5, 0x101AEB30)
    mainMenu_.reset(false);

    // 0x1019F530 sends player 8 and 7 the same three strings. The third
    // comes from TXT rank 5 / TXD rank 0x9D of the PlayerManager's current
    // menu bank. 0x1037B1C4 is the unused TextGet argument; 0x10006150
    // first copies the bank's object into its shared pointer receiver.
    if (g_FIRe_FIRe_Interface) {
        const PlayerManager* pm = PlayerManager::instance();
        const u32 bank = pm ? pm->localizationMenuBank() : 0;
        const std::string prompt =
            StringStruct::textOf(bank ? g_ai_EngineInterface->objectGet(bank) : nullptr, 5, 0x9D, 0);
        const char* args[3] = {"1", "0", prompt.c_str()};

        g_FIRe_FIRe_Interface->eventCall(8, "displayStartScreenEvent", 3, args);
        g_FIRe_FIRe_Interface->eventCall(7, "displayStartScreenEvent", 3, args);
    }
}

void GameFlow::startScreenExit() {
    // 0x1019F610 sends the hide event to both menu displays.
    if (g_FIRe_FIRe_Interface) {
        const char* args[1] = {"0"};
        g_FIRe_FIRe_Interface->eventCall(8, "displayStartScreenEvent", 1, args);
        g_FIRe_FIRe_Interface->eventCall(7, "displayStartScreenEvent", 1, args);
    }
}

void GameFlow::startScreenUpdate() {
    // 0x1019F440: the version line ("/S0.5//jxcyc/Ver. %s" with ai::EngineInterface vt+0x70, at
    // (0.5, 0.9), option 0x3727C5AC, viewport 0), then the menu input with no rows: a code 1 or 2
    // posts 0x19. Its timer is a local 0, under the input's 0.05 s, so no code ever comes
    // (docs/known-bugs.md #130). ("Save disabled (...)" is the debug display's, DAT_10397C88: null.)
    if (g_AIFunctionTable && g_ai_EngineInterface) {
        std::u16string line = u"/S0.5//jxcyc/Ver. ";
        for (const char* c = g_ai_EngineInterface->versionGet(); c && *c; ++c) line += char16_t(u8(*c));
        Gear::Vec3 at{0.5f, 0.9f, 0.0f};
        g_AIFunctionTable->STR_DisplayViewport_W(line.c_str(), &at, 0x3727C5AC, 0);
    }

    i32 selection = 0;
    f32 timer = 0.0f;
    const i32 code = menuInputRead(&selection, 0, &timer, false, 0xFFFF);

    if (code == kMenuConfirm || code == kMenuStart) post(0x19);
}

void GameFlow::mainMenuUpdate(f32 dt) {
    // 0x1019E0E0: while no game is chosen (the menu's state 0x1E), the menu's update while the game's
    // window is active (0x10001BB0), the volume (+0x124) muted while it isn't (0x1018EAE0(0)); once
    // one is, and the save manager is idle, the load's mode (0 a new game, 1 a continue, 2 a dead
    // survivor's: 1 + 0x101BD1A0), +0xD8 / +0xD9 cleared, the state and map the menu chose, event 9,
    // the dialogues ended (0x10298CC0), +0xD8 from the menu's +0xB4 (0 here);
    // then the menu's overlays (0x101B0190)
    Universe* u = Universe::instance();
    const bool active = !g_io_Interface || g_io_Interface->windowActive();
    const auto volumeRestore = [&] {
        if (menuVolume_ == -1 || !u) return;
        u->saves().optionIntSet("volume", menuVolume_);
        u->saves().optionsApply();
        menuVolume_ = -1;
    };

    if (!mainMenu_.ready()) {
        if (!active) {
            if (menuVolume_ == -1 && u) {
                menuVolume_ = u->saves().optionInt("volume", 100);
                u->saves().optionIntSet("volume", 0);
                u->saves().optionsApply();
            }
        } else {
            volumeRestore();
            mainMenu_.update(dt);
        }
    } else {
        volumeRestore();
        if (u && !u->saves().busy()) {
            mode_ = mainMenu_.newGame() ? 0 : (u->saves().newCharacter() ? 2 : 1);
            loadFlagD8_ = mainMenu_.developerList();  // +0xD8 from the menu's +0xB4 (the map launcher's)
            loadFlagD9_ = false;
            stateToLoad_ = mainMenu_.stateToLoad();
            mapId_ = mainMenu_.mapToLoad();
            post(9);
            if (DialogManager* dialogs = DialogManager::instance()) dialogs->cineEnd();  // 0x10298CC0
        }
    }

    mainMenu_.overlayUpdate(dt);
}

void GameFlow::quitToMenu() {
    // 0x101A0760
    post(0x14);
    if (currentIs(kPause)) pauseQuit_ = true;
}

}  // namespace Rabbids
