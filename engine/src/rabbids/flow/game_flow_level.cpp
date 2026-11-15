// The game flow's level change (docs/gameplay/flow/streaming.md 4): another level state asked for
// (event 9), and the loading under a cinematic (0xE) with its "press to continue".

#include <cstdio>

#include "rabbids/dialog/dialog_manager.h"
#include "rabbids/flow/flow_log.h"
#include "rabbids/flow/game_flow.h"
#include "rabbids/flow/save_manager/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/class_registration.h"
#include "rabbids/scripts/activator_event.h"
#include "rabbids/interfaces.h"
#include "rabbids/managers/game_manager.h"
#include "rabbids/managers/viewport_manager.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"
#include "rabbids/random.h"
#include "rabbids/string_struct.h"

namespace rabbids {

// 0x101A4950: the skip button: FIRe's player 9 (HUD_VIDEO) DisplaySkipButtonEvent with "1" and "4"
// (shown) or "0" and "10" (hidden), and the prompt, the players list's menu bank's (+0x1000) file 7,
// entry 0x25 (0x10010D10); the flow's log notes it too (tools)
void zd_SkipButtonShow(bool on) {
    if (g_FIRe_FIRe_Interface) {
        const PlayerManager* pm = PlayerManager::instance();
        StringStruct s;
        s.owner = pm ? pm->localizationMenuBank() : 0;
        s.txtRank = 7;
        s.txdRank = 0x25;
        s.subRank = 0;
        const std::string text = s.text();
        const char* argv[3] = {on ? "1" : "0", on ? "4" : "10", text.c_str()};
        g_FIRe_FIRe_Interface->zd_EventCall(9, "DisplaySkipButtonEvent", 3, argv);
    }

    zd_FlowEvent e{zd_FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "loading: the skip button %s", on ? "shown" : "hidden");
    zd_FlowLogAdd(e);
}

bool zd_PadsJustPressed(u32 mask) {
    // 0x101A13A0: each pad that exists and is in use (io::Interface vt+0x2C, +0x64), its just-pressed
    // test (+0xA4) with the mask
    if (!g_io_Interface) return false;
    for (i32 pad = 0; pad < 4; pad++)
        if (g_io_Interface->zd_PadExists(pad) && g_io_Interface->zd_PadInUse(pad) &&
            g_io_Interface->zd_PadJustPressed(pad, mask))
            return true;

    return false;
}

namespace {
// The press that ends the loading screen: a pad's button 2 just pressed (0x101A13A0(2)), or the
// keyboard table's slots 0, 0x65 and 0x63 (0x100015C0: Escape, Enter, the slot 0x63 key)
bool skipPressed() {
    return zd_PadsJustPressed(2) || zd_KeySlotJustPressed(0, false) || zd_KeySlotJustPressed(0x65, false) ||
           zd_KeySlotJustPressed(0x63, false);
}
}  // namespace

void zd_GameFlow::levelChange(u32 state, i32 mapId, i32 mode, bool postIt) {
    // 0x101A0C00
    mode_ = mode;                             // +0xDC
    loadFlagD8_ = loadFlagD9_ = false;        // +0xD8, +0xD9
    stateToLoad_ = state;                     // +0xB0
    mapId_ = mapId;                           // +0xA8 (the EnumRef copied, 0x102FE270)
    zd_FlowEvent e{zd_FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "level change: %08X, map %d, mode %d", state, mapId, mode);
    zd_FlowLogAdd(e);
    if (postIt)
        post(9);
    else
        dispatch(9);

    // 0x10298CC0: the dialogues ended, their subtitles, voice and cinematic line
    if (DialogManager* dialogs = DialogManager::instance()) dialogs->cineEnd();
}

bool zd_GameFlow::loadingCineGuard() const {
    // 0x1019D0D0: the game manager with a loading cinematic (m_EllipseList, GM+0xE8), a load of mode 3,
    // 4 or 5 (or past 7: the table's bytes at 0x1019D148), and player 0 alive (0x102DBCF0(0), its
    // player's 0x1019A350: the actor's health above 0) or no such player
    const GameManager* gm = GameManager::instance();
    if (!gm || gm->ellipseList().empty()) return false;
    if (mode_ >= 0 && mode_ <= 7 && !(mode_ >= 3 && mode_ <= 5)) return false;
    const PlayerManager* pm = PlayerManager::instance();
    const zd_Player* p = pm ? pm->player(0) : nullptr;
    if (!p) return true;

    return p->actor && p->actor->alive();
}

void zd_GameFlow::loadingCineAction() {
    // 0x1019D830: one of the game manager's loading cinematics, at random past the first when it has
    // more than one (the generator's step % (count - 1)); its object's AI modifier's instance (OBJ_MDFGet
    // 0x45 rank 0, ai::EngineInterface vt+0x2C) into +0xC
    const GameManager* gm = GameManager::instance();
    const std::vector<u32>& list = gm->ellipseList();
    const size_t index = list.size() > 1 ? size_t(i32(g_zd_Random.step()) % i32(list.size() - 1)) : 0;

    cine_ = {};
    cine_.object = list[index] ? g_ai_EngineInterface->zd_LevelObjectGet(list[index]) : nullptr;
    cine_.instance = cine_.object ? instanceOf<ActivatorEvent>(cine_.object) : nullptr;
}

bool zd_GameFlow::frontEndCineGuard() const {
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

void zd_GameFlow::frontEndCineAction() {
    // 0x1019D8D0: the menu's +0xEC is 1 after a new game, 0 after
    // continue. Universe+0x50 is m_IntroCine, +0x54 m_LoadingCine.
    const Universe* u = Universe::instance();
    const u32 key = u ? (mainMenu_.newGame() ? u->introCine() : u->loadingCine()) : 0;
    cine_ = {};
    cine_.object = key && g_ai_EngineInterface ? g_ai_EngineInterface->zd_LevelObjectGet(key) : nullptr;
    cine_.instance = cine_.object ? instanceOf<ActivatorEvent>(cine_.object) : nullptr;
}

void zd_GameFlow::loadingCineEnter() {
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

void zd_GameFlow::loadingCineExit() {
    // 0x1019D7F0: restore the player camera layout and hide the skip button.
    cine_ = {};
    if (ViewportManager* views = ViewportManager::instance()) {
        views->flags &= ~1u;
        views->layout();
    }

    if (skipShown_) {
        skipShown_ = false;
        zd_SkipButtonShow(false);
    }
}

void zd_GameFlow::loadingCineUpdate() {
    // 0x1019D710: once loaded (+1) with a cinematic the player can skip: the skip button shown once,
    // and a press hides it and ends the screen; the cinematic over ends it too (event 0x19)
    bool done = false;
    if (loaded_ && cine_.instance && cine_.instance->userCanSkip()) {
        if (!skipShown_) {
            skipShown_ = true;
            zd_SkipButtonShow(true);
        }

        if (skipPressed()) {
            skipShown_ = false;
            zd_SkipButtonShow(false);

            // [I] The PC's player-manager skip path (0x10289910 -> 0x10289730)
            // dispatches event 6 to the activator; the flow's own
            // 0x1019D710 only posts 0x19. Our loading cinematic is not in
            // the player manager's current slot, so deliver that event here.
            cine_.instance->zd_Cancel();
            done = true;
        }
    }

    if ((cine_.instance && cine_.instance->over()) || done) post(0x19);
}

bool zd_GameFlow::loadingCineIs(const ActivatorEvent* event) const { return event && cine_.instance == event; }

}  // namespace rabbids
