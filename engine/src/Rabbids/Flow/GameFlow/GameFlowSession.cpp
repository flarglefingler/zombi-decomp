#include <algorithm>
#include <cstdio>
#include <vector>
#include <string>

#include "Rabbids/UserInterface/DialogManager.h"
#include "Rabbids/UserInterface/Menus/DeveloperMenus.h"
#include "Rabbids/Flow/GameFlow/GameFlow.h"
#include "Gear/Logging/Trace.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Flow/Universe.h"
#include "Rabbids/Flow/Loading/LoadingManager.h"
#include "Rabbids/Save/SaveManager/SaveManager.h"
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
#include "Rabbids/UserInterface/Menus/MainMenu/MenuControls.h"
#include "Rabbids/UserInterface/Hud/FireManager.h"

// GameFlowSession.cpp: the game flow's state handlers (the enter, exit and update of each state, members of
// GameFlow) for a single-player session and for the front end around it. The machine, its states and its
// transitions are built in GameFlow.cpp; here are the direct start (0x11), the session's set-up (0xC), the
// loading (0xD) and its end (0xF), the set-up (0x10), the session (0x12), the start (0x13), play (0x14) and
// pause (0x15), the credits (0x1C) with the campaign's ending hand-off, the front end's start screen (0xA),
// main menu (0xB) and return load (0x1E).
//
// Was: GameFlowSession.cpp, game_flow_credits.cpp, game_flow_ending.cpp, game_flow_front.cpp
// Specified by: docs/gameplay/flow/campaign.md 2, docs/gameplay/flow/front_end.md,
// docs/gameplay/flow/streaming.md 4. Each part keeps its own comments, addresses and markers.

namespace Rabbids {

// The game flow's states of a single-player session (docs/gameplay/flow/campaign.md 2): the direct
// start (0x11), the loading (0xD, its end 0xF), the set-up (0x10), the start (0x13) and play (0x14),
// under the session's set-up (0xC) and the session (0x12).
namespace {

// GF+0x84's bits used here that GameFlow.h doesn't name (it names kFlagPaused, kFlagInPlay, kFlagMultiplayer,
// kFlagLoading, kFlagLifeEnd, and the machine's events, the pads' masks and the keyboard slots)
constexpr u32 kFlagInSession = 0x1;               // bit 0: a session is running (the menu's in-session background)
constexpr u32 kFlagSinglePlayerCleared = 0x1000;  // [I] unknown: the single player's players are made with it clear
constexpr u32 kFlagCreditsAfterEnding = 0x8000;   // set by Exec_LaunchCredits: the credits lead on to M17

// The rebirth rule (GF+0xE0, docs/gameplay/flow/death.md 2; GameFlow.h names the bits and kRuleDefault)
constexpr u32 kRuleNoRebirth = 4;    // the post-credits M17's: bit 0 clear, a death there is the end
constexpr u32 kRuleSurvival = 0x44;  // Survival mode's

// The load's mode (GF+0xDC)
constexpr i32 kModeNewGame = 0;
constexpr i32 kModeContinue = 1;
constexpr i32 kModeRebirth = 2;  // a new reborn character
constexpr i32 kModePostCreditsM17 = 7;

// The loading manager's modes (0x101B23C0, 0x101B2310)
constexpr i32 kLoadModeOutgame = 1;  // the outgame WOG's: the session's area is unloaded
constexpr i32 kLoadModeSession = 3;  // a session's state, preloaded then requested

// The session's kits (0x1019DB90)
constexpr i32 kCasualFamily = 0xC;          // the profile's family when its own has no kit: the casual survivor
constexpr u32 kFamilyEnumKey = 0x38D018F8;  // the family enum's hash
constexpr u32 kVoiceCount = 3;              // the survivor voice banks of each sex (PC_SoundBank_*_01..03)
constexpr i32 kKindMan = 1;                 // the profile's kind of the man's voice kit, the fallback

// FIRe's players (GameFlow::firePlayersSet masks: one bit per player) and the menu's two displays
constexpr u32 kFirePlayersLoadingScreens = 0x3C0;  // players 6 to 9: the loading screens'
constexpr u32 kFirePlayersPlay = 0x3F7;            // the normal mask of play
constexpr u32 kFirePlayersPauseMenu = 0x180;       // the menu's players 7 and 8
constexpr u32 kFirePlayerMenuCommander = 7;        // HUD_MENU_COMMANDER, the GamePad's twin
constexpr u32 kFirePlayerMenu = 8;                 // HUD_MENU

// Input (io::Interface, the keyboard table's slots, the menu's codes)
constexpr i32 kPlayPadCount = 7;            // io::Interface vt+0xC: 7 pads (the credits scan GameFlow::kPadCount)
constexpr u32 kMouseLeftButton = 1;         // io::Interface vt+0xB0 / vt+0xB4's mask
constexpr i32 kTouchPressed = 0;            // the controller's touchMouse event for the left button
constexpr i32 kTouchReleased = 1;
constexpr i32 kTouchMoved = 8;              // neither pressed nor released
constexpr u32 kMenuInputAllCodes = 0xFFFF;  // menuInputRead's mask: every code

// Texts
constexpr u32 kDebugTextWhite = 0xFFFFFFFF;     // DebugText's colour
constexpr i64 kVersionLineOption = 0x3727C5AC;  // STR_DisplayViewport_W's option: 1e-5 as float bits, one frame
constexpr i32 kLanguageJapanese = 0x1A;         // the text language that flags the credits movie
constexpr i32 kLanguageSecondFlagged = 7;       // [I] unknown: the other text language that flags it
constexpr i32 kMenuTextRankBack = 0x52;         // the menu bank's BACK (front_end.md), the credits' title
constexpr i32 kStartPromptFile = 5;             // TXT rank 5 of the menu bank (0x1019F530)
constexpr i32 kStartPromptRank = 0x9D;          // TXD rank 0x9D: the start screen's prompt
constexpr f32 kLoadingEndTextDelay = 1.5f;      // the loading end's texts' flags, 1.5 s after its enter
constexpr i32 kDefaultVolume = 100;             // the volume option's default

// Sounds of the in-game menu bank (0x101A0290) and the helper's flags
constexpr i32 kPauseSoundItem = 5;  // the one-shot pause sound
constexpr i32 kPauseBedItem = 10;   // the tracked bed
constexpr i64 kHelperFlagsAll = i64(0xFFFFFFFFu);

// The ending: M17_TowerSAS1.wog, loaded in mode 7 when the credits end after Exec_LaunchCredits (0x1019E560)
constexpr u32 kM17TowerState = 0xADD19E04;
constexpr i32 kM17TowerMapId = 10;
constexpr f32 kCreditsCountdown = 500.0f;  // minus GF+0x94, the flow's clock
constexpr f32 kStartFadeInSeconds = 2.0f;  // the start's fade in from black

LoadingManager* loadingManager() {
    Universe* universe = Universe::instance();
    return universe ? &universe->loading() : nullptr;
}

SaveManager* saveManager() {
    Universe* universe = Universe::instance();
    return universe ? &universe->saves() : nullptr;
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
    rule_ = kRuleDefault;
}

void GameFlow::directStartEnter() {
    // 0x1019CF30
    firePlayersOff();  // 0x1019F8E0

    // (the save manager's event 6, 0x101BCAC0: [I] its machine isn't made)
    if (SaveManager* saves = saveManager(); saves && !saves->hasProfile()) {
        saves->newGame(0);  // 0x101BCE10, 0x101BB750
    }

    // The main menu's reset, not started (0x101AFF50(0) on +0xCC: its players 0x240 or 0x180 on, its
    // first reset spent, so that a return to the menu opens its top list), then its close (0x101A6B30)
    mainMenu_.reset(false);
    mainMenu_.close();

    if (PlayerManager* players = PlayerManager::instance()) players->playersRemove();  // 0x102DC5B0
    playersMake();  // 0x1019CDE0
}

void GameFlow::playersMake() {
    // 0x1019CDE0: single player (+0x84 bit 6 clear): +0x84 & ~0x1000, the controller's pad
    // (0x10196F80(1): io::Interface vt+0x20, the Xbox pad's index, -1 without a pad) and player 0 on
    // it, type 1 with the flag that becomes the game player's +0x25 (0x102DC630(0, pad, 1, 1)). (The
    // multiplayer's two players and DAT_10395FE4's +0x8C / 0x102DF440: [I] not mirrored)
    flags_ &= ~kFlagSinglePlayerCleared;
    const i32 pad = g_io_Interface ? g_io_Interface->xboxPadIndex() : -1;
    if (PlayerManager* players = PlayerManager::instance()) players->playerAdd(0, pad, 1, true);
}

void GameFlow::directStartUpdate() {
    // 0x1019CEC0: the loaded state (loading::Interface vt+0x20(0)) to load, +0xD8/+0xD9 cleared and
    // +0xDC (the mode) 0, the map (+0xA8) the null one, event 9 dispatched (-> 0xD), the dialogues
    // ended (0x10298CC0: their subtitles, voice and cinematic line), +0xD8 put back after it
    const bool savedLoadFlagD8 = loadFlagD8_;
    stateToLoad_ = g_loading_Interface ? g_loading_Interface->stateGet(0) : 0;
    loadFlagD8_ = loadFlagD9_ = false;

    // The tools' no-menu boot enters the direct-start state even for a saved slot. A real
    // continue arrives here through the menu with mode 1, or 2 for a new reborn character.
    const SaveManager* saves = saveManager();
    if (saves && saves->continued()) {
        mode_ = saves->continuedRebirth() ? kModeRebirth : kModeContinue;
    } else {
        mode_ = kModeNewGame;
    }

    mapId_ = 0;  // (0x102FE270 with the null EnumRef)
    dispatch(kEventLevelChange);

    if (DialogManager* dialogs = DialogManager::instance()) dialogs->cineEnd();  // 0x10298CC0
    loadFlagD8_ = savedLoadFlagD8;
}

void GameFlow::loadingEnter() {
    // 0x1019E040: +0x84 | 0x100, +0xD9 = 0, the world paused now (WOR_PauseApply(0, 0, 1, 0)), (the
    // async downloads' 0x102EDAB0 with the map, [I] not mirrored), +0 and +1 cleared, the state
    // preloaded with mode 3 (0x101B23C0)
    flags_ |= kFlagLoading;
    loadFlagD9_ = false;
    g_AIFunctionTable->WOR_PauseApply(0, 0, 1, 0);
    loadRequested_ = loaded_ = false;

    if (LoadingManager* loading = loadingManager()) loading->preload(stateToLoad_, kLoadModeSession);
}

void GameFlow::loadingExit() {
    // 0x1019E0B0: the world unpaused (now when +0xD8), +0x84 & ~0x100
    g_AIFunctionTable->WOR_UnPauseApply(0, 0, loadFlagD8_ ? 1 : 0, 0);
    flags_ &= ~kFlagLoading;
}

void GameFlow::loadingUpdate() {
    // 0x1019DB90
    LoadingManager* loading = loadingManager();
    if (!loading) return;
    const bool ready = loading->isPreloaded(stateToLoad_) || loading->isLoaded(stateToLoad_);

    // (DAT_10396B34's +0x44, rabbids::AsyncDownloadManager's pending downloads: [I] that manager isn't
    // loaded here, so none)
    const bool downloadsIdle = true;
    if (!loadRequested_) {
        if (ready && downloadsIdle) {
            // The session's kits, the loader's request after the state (docs/gameplay/flow/streaming.md 4;
            // the tools load the kits' objects themselves, docs/deviations.md T10):
            // Ours (co-op, docs/after-finishing/coop.md 12.19): every player's survivor is settled and known before the kits are chosen
            // (a new one is picked here, not at the player manager's start, so its family's kit and voice kit are the ones loaded), and
            // the others' families' kits go in with ours: the wait is a few frames at most
            std::vector<u32> sessionKits;
            if (CoopLink::active()) {
                SaveManager* coopSaves = saveManager();
                if (coopSaves && !CoopLink::survivorsStep(*coopSaves, sessionKits)) return;
            }

            std::vector<u32> kits;
            SaveManager* saves = saveManager();
            const PlayerManager* players = PlayerManager::instance();
            const CharactersCyclingManager* cycling = CharactersCyclingManager::instance();

            // the player character's: the player manager's m_WogList entry of the profile's family
            // (0x102DB6C0), else the profile's family set to 0xC (0x101BE890) and that one's
            const u32 casualKit = players ? players->wogOf(kCasualFamily) : 0;
            u32 characterKit = players && saves ? players->wogOf(saves->family()) : 0;
            if (characterKit == 0) {
                if (saves) saves->familySet(kCasualFamily);
                characterKit = casualKit;
            }

            kits.push_back(characterKit);

            // the survivor's voice: one step of the generator always, the profile's voice set to it % 3
            // when it has none (0x101BE880); the characters manager's voice kit of the profile's kind
            // (0x102BD260), else the man's: the fallback sets the profile's family to 0xC, not its kind
            // (known-bugs #108)
            const u32 voiceDraw = g_zd_Random.step();
            if (saves && saves->voice() == -1) saves->voiceSet(i32(voiceDraw % kVoiceCount));
            const i32 voiceIndex = saves ? saves->voice() : -1;
            const u32 manVoiceKit = cycling ? cycling->soundBankWog(kKindMan, voiceIndex) : 0;
            u32 voiceKit = cycling && saves ? cycling->soundBankWog(saves->kind(), voiceIndex) : 0;

            if (voiceKit == 0) {
                if (saves) saves->familySet(kCasualFamily);
                voiceKit = manVoiceKit;
            }

            kits.push_back(voiceKit);

            // 0x1019DB90 -> 0x101BCD00: the former survivor needs its own
            // character group when its record belongs to this map. The new
            // survivor's kit need not contain that outfit's templates.
            if (const auto* record = saves ? saves->lastZombieForMap(mapId_) : nullptr) {
                const reflx::View dna({}, &record->dna, {}, nullptr);
                const i32 family =
                    dna.structField("m_SpawnData").structField("m_Family").i32Field("m_value").value_or(0);
                u32 formerSurvivorKit = players ? players->wogOf(family) : 0;

                if (!formerSurvivorKit) {
                    saves->lastZombieFamilySet(kCasualFamily, kFamilyEnumKey);  // 0x101BE8A0
                    formerSurvivorKit = casualKit;
                }

                kits.push_back(formerSurvivorKit);
            }

            // (ours, co-op: the other players' survivors' families' kits)
            for (const u32 kit : sessionKits)
                if (std::find(kits.begin(), kits.end(), kit) == kits.end()) kits.push_back(kit);

            // The multiplayer AI manager's +0x98 list remains outside this
            // single-player host (T88).
            {
                FlowEvent note{FlowEvent::kNote};
                std::snprintf(note.text, sizeof(note.text),
                              "loading: the session's kits %08X %08X (the voice kit's index %d)", kits[0], kits[1],
                              voiceIndex);
                flowLogAdd(note);
            }

            loading->kitsSet(kits);                                  // 0x101B24A0
            loading->request(stateToLoad_, kLoadModeSession, true);  // 0x101B2310(state, 3, 1)
            loadRequested_ = true;
        } else if (!loading->isWantedPreload(stateToLoad_) && !loading->isWantedLoad(stateToLoad_) &&
                   !loading->isLoaded(stateToLoad_)) {
            loading->preload(stateToLoad_, kLoadModeSession);  // 0x101B23C0
        }

        return;
    }

    if (!loaded_) {
        const bool idle = ready && loading->idle();  // 0x101B1E30
        const SaveManager* saves = saveManager();
        if (idle && downloadsIdle && !(saves && saves->busy()) && CoopLink::areaReady()) loaded_ = true;  // 0x101BD0E0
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
    firePlayersSet(kFirePlayersLoadingScreens);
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
    if (!loadingEndShown_ && g_AIFunctionTable->TIME_Elapsed(loadingEndTime_, kLoadingEndTextDelay)) {
        displayDirty_ = displayDirty_ || !(display18_ && display20_ && !display19_);
        display18_ = true;
        display19_ = false;
        display1B_ = !display20_;
        display20_ = true;
        loadingEndShown_ = true;
    }

    DebugText::print(0.5f, 0.05f, kDebugTextWhite, "LOADING...");
    if (loaded_) {
        CoopLink::areaRelease();
        if (SaveManager* saves = saveManager()) saves->restore();
        post(kEventLoaded);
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
    if (mode_ == kModePostCreditsM17) {
        rule_ = kRuleNoRebirth;
    } else if (SaveManager* saves = saveManager(); saves && saves->survivorMode()) {
        rule_ = kRuleSurvival;
    }

    if (PlayerManager* players = PlayerManager::instance()) {
        if (players->playersReady()) {
            players->playerSpawn(0);
            if (SaveManager* saves = saveManager()) saves->playerApply();  // 0x101BE380 after the actor's creation
            if (PlayableActor* actor = players->actor()) actor->hudNewActor();  // T80(3): fresh actor's gauge cache

            if (const Player* player = players->slot(0)) {
                if (Hud* hud = gameHud()) hud->drcHudSet(player->drc);
            }
        }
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
    const PlayerManager* players = PlayerManager::instance();
    const EntityManager* entities = EntityManager::instance();
    if (!players || !players->playersReady()) return;
    if (entities && entities->busy() && setUpTime_ <= 1.0f) return;
    post(kEventSetUpDone);
}

void GameFlow::inSessionEnter() {
    // 0x1019D1A0: +0x84 & ~0x28 | 1, +0x14 = 0
    flags_ = (flags_ & ~(kFlagInPlay | kFlagLifeEnd)) | kFlagInSession;
    lifeEnded_ = false;
}

void GameFlow::inSessionExit() {
    // 0x1019D1C0: +0x84 & ~0x29; (in multiplayer the second player's... ; the zombie-friend
    // manager's 0x102CCE90, the DRC manager's application 0xB (0x101E8260), the player manager's
    // 0x102DC140 and +0x111C: [I] not mirrored)
    flags_ &= ~(kFlagInPlay | kFlagLifeEnd | kFlagInSession);
}

void GameFlow::startEnter() {
    // 0x1019D320: each active player placed at the level manager's player spawn (0x100DF660: +0x94,
    // the commander's +0x9C for a player of state 1; its object's matrix, vt+0x3C, else the identity
    // DAT_1035C090) offset along its X axis by the player's rank (0x102DC6D0); a player 0 of state 0
    // takes the main menu's profile name (+0xCC +0xF4, [I] no menu); the AI manager's +0x60's +0x290
    // = 1 ([I] not loaded). (The multiplayer's camera and behaviour: not mirrored.) With the SFX
    // manager, in multiplayer or a load's mode other than 0, a fade in from black over 2 s
    // (0x1028E960({1, 2.0, black, -1}))
    PlayerManager* players = PlayerManager::instance();
    if (players && players->playersReady()) {
        const LevelManager* level = LevelManager::instance();
        OBJ* spawn = level ? level->spawn(0) : nullptr;
        Gear::Mat4 spawnMatrix = Gear::Mat4::identity();

        if (spawn) spawn->matrixGetM44(&spawnMatrix);

        // (rank 0: no offset)
        players->playerPlace(0, spawnMatrix);
    }

    if (SFXManager* sfx = SFXManager::instance(); sfx && ((flags_ & kFlagMultiplayer) || mode_ != kModeNewGame)) {
        sfx->fade({1, kStartFadeInSeconds, 0, -1});
    }
}

void GameFlow::startUpdate() {
    // 0x1019D310: event 0xC
    post(kEventStartDone);
}

void GameFlow::playEnter() {
    // 0x1019F280: +0x84 | 0x20; from the start (event 0xC) with no game manager or its HUD's gauges
    // shown (0x10288C10) the players 0x3F7; single player (the players' count < 2, bit 6 clear): the
    // HUD's start (0x1012CF70)
    flags_ |= kFlagInPlay;
    const GameManager* game = GameManager::instance();
    if (machine_.event() == kEventStartDone && (!game || game->hudGaugesShown())) firePlayersSet(kFirePlayersPlay);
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
    if (PlayerManager* players = PlayerManager::instance(); players && g_io_Interface) {
        if (Player* player = players->player(0); player && player->controller) {
            Gear::Vec3 at{};
            g_io_Interface->mousePosition(&at);
            i32 touchEvent = kTouchMoved;
            if (g_io_Interface->mouseJustPressed(kMouseLeftButton)) {
                touchEvent = kTouchPressed;
            } else if (g_io_Interface->mouseJustReleased(kMouseLeftButton)) {
                touchEvent = kTouchReleased;
            }

            player->controller->touchMouse(at.x, at.y, touchEvent);
        }
    }

    if (flags_ & kFlagMultiplayer) return;
    if (const PlayerManager* players = PlayerManager::instance(); players && !players->cinematicAllowsPause()) return;

    const DRCManager* drc = DRCManager::instance();
    const bool gate = !drc || drc->pauseMayCome();
    const bool keyboard = slotKeyJustPressed(kSlotKeyEscape, false) && gate;
    bool pad = false;

    if (g_io_Interface) {
        for (i32 i = 0; i < kPlayPadCount; ++i) {  // io::Interface vt+0xC: 7 pads
            pad = pad || (g_io_Interface->padExists(i) && g_io_Interface->padInUse(i) &&
                          g_io_Interface->padJustPressed(i, kPadMaskStart));
        }
    }

    pad = pad && gate;
    // Ours (co-op): in a session the window's focus loss does not pause (T500)
    const bool inactive = g_ai_EngineInterface && !g_ai_EngineInterface->applicationActive() && !CoopLink::active();
    if (!pad && !keyboard && !inactive) return;
    if (!mainMenu_.overlayShown()) post(kEventPause);
}

void GameFlow::pauseEnter() {
    // 0x1019EF20 -> 0x101A0290, 0x101A46A0: save the FIRe mask, show menu players 7/8, set the pause
    // flag, pause world level 0 and enter the menu's state 0x1F. (With +0x120, a pad's pause, the
    // player manager's DRC views: not mirrored.)
    pauseFirePlayers_ = firePlayers_;
    firePlayersSet(kFirePlayersPauseMenu);
    if (GameManager* game = GameManager::instance()) {
        // 0x101A0290: the one-shot pause sound, then the tracked bed when
        // no other tracked sound from this bank is still playing.
        SoundKitPlayer& sounds = game->ingameMenuSounds();
        sounds.playItem(kPauseSoundItem, false, nullptr, 0, false, kHelperFlagsAll);
        if (!soundListPlaying(sounds.tracked()))
            sounds.playItem(kPauseBedItem, true, nullptr, 0, false, kHelperFlagsAll);
    }

    // 0x101A0290: the pause flag (+0x84 bit 4: DialogManager's update stops, 0x102992D0), the
    // display texts' dirty flag (+0x1F), +0x11E cleared (+0x8C, +0xF5: not mirrored), the world paused
    flagsSet(kFlagPaused, true);
    displayDirty_ = true;
    pauseQuit_ = false;  // +0x11E

    // Ours (co-op): in a session the world runs under the pause menu (T500; the local player's input is locked
    // instead, PlayerManager::cinematicLocksInputs)
    if (!CoopLink::active()) {
        g_AIFunctionTable->WOR_PauseApply(0, 0, 1, 0);
    } else {
        Gear::trace(Gear::Channel::CoopEvent, "coop pause opened: the world keeps running\n");
        CoopLink::pausedSet(true);  // (frozen only while everyone's pause is open, 12.27)
    }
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
    if (!CoopLink::active())
        g_AIFunctionTable->WOR_UnPauseApply(0, 0, 0, 0);
    else
        CoopLink::pausedSet(false);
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

    if (LoadingManager* loading = loadingManager()) loading->request(loading->outgameWog(), kLoadModeOutgame, false);
    if (DialogManager* dialogs = DialogManager::instance()) dialogs->cineEnd();
}

void GameFlow::frontEndLoadUpdate() {
    // 0x1019D6A0 -> 0x1019F950: leave only after the outgame state and
    // pending profile operations finish; until then "LOADING OUTGAME MAP..." with the developer text printer
    Universe* universe = Universe::instance();
    if (universe && universe->loading().isLoaded(universe->loading().outgameWog()) && !universe->saves().busy()) {
        post(kEventOutgameLoaded);
        return;
    }

    DebugText::print(0.5f, 0.05f, kDebugTextWhite, "LOADING OUTGAME MAP...");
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
    flags_ |= kFlagCreditsAfterEnding;
    post(kEventCredits);
}

void GameFlow::creditsEnter() {
    // 0x1019E6B0: the same shipped presentation as menu credits, with the world paused.
    const SaveManager& saves = Universe::instance()->saves();
    const i32 language = saves.running().languageText;
    const char* japanese = language == kLanguageJapanese || language == kLanguageSecondFlagged ? "1" : "0";

    creditsEnding_ = false;
    creditsFinished_ = 0;
    creditsTime_ = 0;
    menuEvent(kFirePlayerMenuCommander, "displayCreditsEvent", {"1", japanese, "0"});
    const std::string title = menuText(kMenuTextRankBack);
    menuEvent(kFirePlayerMenu, "displayCreditsEvent", {"1", "4", title.c_str(), japanese, "7500"});
    mainMenu_.creditsMusicSet(true);
    g_AIFunctionTable->WOR_PauseApply(0, 0, 1, 0);
}

void GameFlow::creditsExit() {
    // 0x1019E7F0
    menuEvent(kFirePlayerMenu, "displayCreditsEvent", {"0"});
    menuEvent(kFirePlayerMenuCommander, "displayCreditsEvent", {"0"});
    mainMenu_.creditsMusicSet(false);
    g_AIFunctionTable->WOR_UnPauseApply(0, 0, 0, 0);
}

void GameFlow::creditsUpdate(f32 dt) {
    // 0x1019E560: completion consumes a one-shot FIRe command. The countdown subtracts
    // GameFlow's existing +0x94 clock, not dt or a new credits clock.
    if (FireManager* fire = FireManager::instance()) {
        if (fire->commandGet("CreditsFinished") != 0) ++creditsFinished_;
    }

    if (creditsFinished_ == 1) {
        creditsEnding_ = true;
        creditsFinished_ = 0;
        creditsTime_ = kCreditsCountdown;
    }

    bool done = creditsEnding_ && creditsTime_ <= 0;
    if (creditsEnding_ && creditsTime_ > 0) creditsTime_ -= clock_;
    bool confirm = slotKeyJustPressed(kSlotKeyEnter, false) || slotKeyJustPressed(kSlotKeyAlternate, false);

    if (g_io_Interface) {
        for (i32 pad = 0; pad < kPadCount; ++pad) {
            confirm = confirm || (g_io_Interface->padExists(pad) && g_io_Interface->padInUse(pad) &&
                                  g_io_Interface->padJustPressed(pad, kPadMaskConfirm));
        }
    }

    if (done || confirm) {
        if (!(flags_ & kFlagCreditsAfterEnding)) {
            quitToMenu();
        } else {
            flags_ &= ~kFlagCreditsAfterEnding;
            Universe::instance()->saves().snapshot();
            levelChange(kM17TowerState, kM17TowerMapId, kModePostCreditsM17, true);
            if (DialogManager* dialogs = DialogManager::instance()) dialogs->cineEnd();  // 0x10298CC0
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
        saves.snapshot();  // 0x101C0020
        saves.gameOverMark();  // 0x101BFB60(0): the profile's gameover flag, no death counted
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
        const PlayerManager* players = PlayerManager::instance();
        const u32 bank = players ? players->localizationMenuBank() : 0;
        const std::string prompt = StringStruct::textOf(bank ? g_ai_EngineInterface->objectGet(bank) : nullptr,
                                                        kStartPromptFile, kStartPromptRank, 0);
        const char* args[3] = {"1", "0", prompt.c_str()};

        g_FIRe_FIRe_Interface->eventCall(kFirePlayerMenu, "displayStartScreenEvent", 3, args);
        g_FIRe_FIRe_Interface->eventCall(kFirePlayerMenuCommander, "displayStartScreenEvent", 3, args);
    }
}

void GameFlow::startScreenExit() {
    // 0x1019F610 sends the hide event to both menu displays.
    if (g_FIRe_FIRe_Interface) {
        const char* args[1] = {"0"};
        g_FIRe_FIRe_Interface->eventCall(kFirePlayerMenu, "displayStartScreenEvent", 1, args);
        g_FIRe_FIRe_Interface->eventCall(kFirePlayerMenuCommander, "displayStartScreenEvent", 1, args);
    }
}

void GameFlow::startScreenUpdate() {
    // 0x1019F440: the version line ("/S0.5//jxcyc/Ver. %s" with ai::EngineInterface vt+0x70, at
    // (0.5, 0.9), option 0x3727C5AC, viewport 0), then the menu input with no rows: a code 1 or 2
    // posts 0x19. Its timer is a local 0, under the input's 0.05 s, so no code ever comes
    // (docs/known-bugs.md #130). ("Save disabled (...)" is the debug display's, DAT_10397C88: null.)
    if (g_AIFunctionTable && g_ai_EngineInterface) {
        std::u16string line = u"/S0.5//jxcyc/Ver. ";
        for (const char* versionChar = g_ai_EngineInterface->versionGet(); versionChar && *versionChar; ++versionChar) {
            line += char16_t(u8(*versionChar));
        }

        Gear::Vec3 at{0.5f, 0.9f, 0.0f};
        g_AIFunctionTable->STR_DisplayViewport_W(line.c_str(), &at, kVersionLineOption, 0);
    }

    i32 selection = 0;
    f32 timer = 0.0f;
    const i32 code = menuInputRead(&selection, 0, &timer, false, kMenuInputAllCodes);

    if (code == kMenuConfirm || code == kMenuStart) post(kEventNext);
}

void GameFlow::mainMenuUpdate(f32 dt) {
    // 0x1019E0E0: while no game is chosen (the menu's state 0x1E), the menu's update while the game's
    // window is active (0x10001BB0), the volume (+0x124) muted while it isn't (0x1018EAE0(0)); once
    // one is, and the save manager is idle, the load's mode (0 a new game, 1 a continue, 2 a dead
    // survivor's: 1 + 0x101BD1A0), +0xD8 / +0xD9 cleared, the state and map the menu chose, event 9,
    // the dialogues ended (0x10298CC0), +0xD8 from the menu's +0xB4 (0 here);
    // then the menu's overlays (0x101B0190)
    Universe* universe = Universe::instance();
    const bool active = !g_io_Interface || g_io_Interface->windowActive();
    const auto volumeRestore = [&] {
        if (menuVolume_ == -1 || !universe) return;
        universe->saves().optionIntSet("volume", menuVolume_);
        universe->saves().optionsApply();
        menuVolume_ = -1;
    };

    if (!mainMenu_.ready()) {
        if (!active) {
            if (menuVolume_ == -1 && universe) {
                menuVolume_ = universe->saves().optionInt("volume", kDefaultVolume);
                universe->saves().optionIntSet("volume", 0);
                universe->saves().optionsApply();
            }
        } else {
            volumeRestore();
            mainMenu_.update(dt);
        }
    } else {
        volumeRestore();
        if (universe && !universe->saves().busy()) {
            // (a nested ternary: an if/else chain compiles to other instructions, checked with cleanup_tucheck.py)
            mode_ =
                mainMenu_.newGame() ? kModeNewGame : (universe->saves().newCharacter() ? kModeRebirth : kModeContinue);
            loadFlagD8_ = mainMenu_.developerList();  // +0xD8 from the menu's +0xB4 (the map launcher's)
            loadFlagD9_ = false;
            stateToLoad_ = mainMenu_.stateToLoad();
            mapId_ = mainMenu_.mapToLoad();
            post(kEventLevelChange);
            if (DialogManager* dialogs = DialogManager::instance()) dialogs->cineEnd();  // 0x10298CC0
        }
    }

    mainMenu_.overlayUpdate(dt);
}

void GameFlow::quitToMenu() {
    // 0x101A0760
    post(kEventQuitToMenu);
    if (currentIs(kPause)) pauseQuit_ = true;
}

}  // namespace Rabbids
