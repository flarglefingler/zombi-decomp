// The single-player death and rebirth states (Rabbids.win32.f.dll 0x1019EB40, 0x1019E870,
// 0x101A03E0 and 0x101A0C70). The front-end recap movie and rebirth Bink are not loaded yet;
// their state changes are retained and logged for the tools.

#include <cstdio>

#include "rabbids/flow/game_flow.h"
#include "rabbids/flow/flow_log.h"
#include "rabbids/flow/loading_manager.h"
#include "rabbids/flow/save_manager.h"
#include "rabbids/flow/universe.h"
#include "rabbids/interfaces.h"
#include "rabbids/player/player_manager.h"
#include "rabbids/player/playable_actor/playable_actor.h"

namespace rabbids {

namespace {
void note(const char* message) {
    zd_FlowEvent e{zd_FlowEvent::kNote};
    std::snprintf(e.text, sizeof(e.text), "%s", message);
    zd_FlowLogAdd(e);
}

bool confirmPressed() {
    // 0x1019E870: 0x101A13A0(1), then keyboard slots 0x65 and 0x63.
    if (g_io_Interface) {
        for (i32 pad = 0; pad < 4; pad++)
            if (g_io_Interface->zd_PadExists(pad) && g_io_Interface->zd_PadInUse(pad) &&
                g_io_Interface->zd_PadJustPressed(pad, 1)) return true;
    }
    return zd_KeySlotJustPressed(0x65, false) || zd_KeySlotJustPressed(0x63, false);
}
}  // namespace

void zd_GameFlow::deathBookkeeping(i32, bool infected) {
    // 0x101A03E0: once in a life, and never for multiplayer. The Buddha and online guards are
    // not reachable in this local session. Scripted death triggers and map pins are [I] gaps.
    if (lifeEnded_ || (flags_ & kFlagMultiplayer)) return;
    Universe* universe = Universe::instance();
    SaveManager* saves = universe ? &universe->saves() : nullptr;
    const PlayerManager* players = PlayerManager::instance();
    const PlayableActor* actor = players ? players->actor() : nullptr;
    if (!saves || !actor) return;
    if (rule_ & 1) {
        // 0x1019A150; 0x10288EA0 can move a death inside a ProhibitedPlayerZombie zone to that
        // zone's object. The zones' class is not mirrored yet, so keep the measured position [I].
        const core::Vec3 position = actor->object->zd_PosGet();
        if (rule_ & 8) saves->lastZombieRecord(mapId_, position, infected);  // 0x101BFE90
        // Rule bits 1, 4 and 5 also drive the GamePad app and map markers [I].
    }
    // The snapshot is after the old survivor's zombie record and before the new player's state.
    saves->snapshot();  // 0x101C0020
    if (rule_ & 1) {
        saves->rebirth((rule_ & 0x80) == 0);  // 0x101BB790(1, !bit7)
        const LoadingManager& loading = universe->loading();
        const u32 state = rebirthState_ ? rebirthState_ : loading.rebirthWogByMission().key();
        const i32 map = loading.rebirthMapId();
        saves->resumeSet(state, map);  // 0x101BFC20
    } else {
        saves->gameOver();  // 0x101BFB60(1)
    }
    if (rule_ & 4) saves->requestProfileSave();  // 0x101BE7D0
    lifeEnded_ = true;
}

void zd_GameFlow::deathEnter() {
    // 0x1019EB40: the screen's time resets, the jamming/score panel is sent if bit 6, then
    // 0x101A03E0. The death doesn't pause the single-player world.
    deathTime_ = 0.0f;
    flags_ &= ~0x4000u;
    if (rule_ & 0x40) note("death: GamePad jamming on");
    // (the kind and the infection from the player's actor: vt+0x158, vt+0x154 on its +0x358)
    const PlayerManager* players = PlayerManager::instance();
    const PlayableActor* actor = players ? players->actor() : nullptr;
    const u32 by = actor ? actor->killedBy() : 0;
    deathBookkeeping((by & 0x210000) != 0 ? 2 : 1, (by & 0x1210000) != 0);
}

void zd_GameFlow::deathExit() {
    // 0x1019EE40: the GamePad jamming off. A fade is requested except in modes 1, 2 and 4;
    // the SFX fade manager is not mirrored [I].
    note("death: GamePad jamming off");
}

void zd_GameFlow::rebirthLoad() {
    // 0x101A0C70: mode 2, the rebirth state and map chosen at bookkeeping, event 9.
    const SaveManager& saves = Universe::instance()->saves();
    levelChange(saves.resumeWog(), saves.resumeMapId(), 2, true);
    // REBIRTH_Total.wog's ActivatorEvent and Bink playback belong to package 10. This
    // start/stop stand-in marks the event that its Test_PlayerRebirth (mode 2) would start.
    note("rebirth: cinematic start (video stand-in)");
    note("rebirth: cinematic stop (video stand-in)");
}

void zd_GameFlow::deathUpdate(f32 dt) {
    // 0x1019E870: exactly over three seconds, then the recap once and the confirmation.
    deathTime_ += dt;
    if (!(deathTime_ > 3.0f) || !PlayerManager::instance() || !PlayerManager::instance()->actor()) return;
    if (!(rule_ & 0x40)) return;  // rules 2/3 wait for a scripted rebirth or load
    if (!(flags_ & 0x4000u)) {
        flags_ |= 0x4000u;
        if (SaveManager* saves = &Universe::instance()->saves()) saves->deathRecap();  // 0x101A3D30
    }
    if (!confirmPressed()) return;
    const SaveManager& saves = Universe::instance()->saves();
    if (saves.survivorMode())
        post(0x1B);  // credits, 5
    else if (rule_ & 1)
        rebirthLoad();
    else
        post(0x14);  // back to the front end
}

}  // namespace rabbids
