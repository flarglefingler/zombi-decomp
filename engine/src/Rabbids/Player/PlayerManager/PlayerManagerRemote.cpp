// The body of another machine's player in a co-op session (PlayerManager.h, remotePlayerMake). Ours: the DLL has no
// network player (docs/after-finishing/coop/original-hooks.md 2.1); its 0x102D93A0 makes a slot's actor as a copy of
// the playable model through the entity manager, which this does for a remote slot, at once.
#include "Gear/Logging/Log.h"
#include "Rabbids/Coop/CoopLink.h"
#include "Rabbids/Library/Library.h"
#include "Rabbids/Player/PlayerManager/PlayerManager.h"

namespace Rabbids {

PlayableActor* PlayerManager::remotePlayerMake(u32 index) {
    if (index == kLocalSlot || index >= kSlotCount) return nullptr;

    // The slot, with no pad: the game flow's own adder (0x102DC630) is the local player's
    if (!slotActive_[index]) playerAdd(index, -1, 0, false);
    Player& remote = players_[index];
    remote.remote = true;
    if (remote.actor) return remote.actor;

    const ai::AIFunctionTable& ai = *g_AIFunctionTable;
    OBJ* actorModel = g_ai_EngineInterface->objectGet(m_KeyPlayableModelObject);
    if (!actorModel) {
        Gear::logCoded("Rabbids", Gear::Severity::Error, 9014,
                       "rabbids::PlayerManager: no playable model object ($k%08X) for a remote player",
                       m_KeyPlayableModelObject);
        return nullptr;
    }

    PlayableActor* actor = instanceOf<PlayableActor>(ai.OBJ_Duplicate(actorModel));
    if (!actor) {
        Gear::logCoded("Rabbids", Gear::Severity::Error, 9015,
                       "rabbids::PlayerManager: the remote player's actor has no gamecode instance");
        return nullptr;
    }

    // The actor points back at its player (+0x328); with no manager, camera or puppet its update does nothing
    remote.actor = actor;
    actor->setPlayer(&remote);

    // Applying (its AI modifier starts and hooks the world's after-physics callback), not rendered: no puppet to show
    actor->controlSet(true, false);

    return actor;
}

void PlayerManager::remotePlayerRemove(u32 index) {
    if (index == kLocalSlot || index >= kSlotCount || !slotActive_[index] || !players_[index].remote) return;

    Player& remote = players_[index];
    if (PlayableActor* actor = remote.actor) {
        // Not through the actor's destructor first: the manager was never set on it, so nothing points back
        remote.actor = nullptr;
        actor->remoteWeaponRelease();  // (its weapon is armed by it: it lets go before the body goes)
        g_AIFunctionTable->OBJ_DestroyRequest(actor->object);
    }

    if (count_ > 0) count_--;
    slotActive_[index] = false;
    remote = Player{};
}

void PlayerManager::remoteActorDestroyed(const PlayableActor* actor) {
    for (u32 index = 1; index < kSlotCount; index++) {
        if (!slotActive_[index] || !players_[index].remote || players_[index].actor != actor) continue;

        if (count_ > 0) count_--;
        slotActive_[index] = false;
        players_[index] = Player{};
        CoopLink::bodyGone(index);

        return;
    }
}

}  // namespace Rabbids
