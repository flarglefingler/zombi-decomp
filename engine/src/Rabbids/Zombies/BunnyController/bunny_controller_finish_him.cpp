#include "Rabbids/Behaviours/Zombies/behaviour_finish_him_freeze.h"
#include "Rabbids/Behaviours/behaviour_table.h"
#include "Rabbids/Zombies/BunnyController/bunny_controller.h"

// The default controller's part in the player's finishing blow: the freeze (state 8) and its end.
// docs/gameplay/melee.md 6, docs/gameplay/zombies.md 4.
namespace rabbids {

void BunnyController::finishHimFreeze() {
    // 0x10096320 (called by the actor's begin delegate 0x10098AD0 on its +0x2F0): the dispatch
    // follows whether or not the handle held a behaviour
    if (!handle_.null()) handleKill(true);
    machine_.dispatch(9);
}

void BunnyController::finishHimRelease() {
    // 0x100990E0 (the end delegate 0x100991A0)
    if (!handle_.null()) handleKill(false);
    machine_.dispatch(0x12);
}

void BunnyController::finishHimEnter() {
    // 0x100B7BA0: behaviour 0x59 (the table's, or the class 0x10324200 when the slot has no
    // factory) started resumable into the handle
    std::unique_ptr<Behaviour> b = bunnyBehaviourTable().create(0x59);
    if (!b) b = std::make_unique<BehaviourFinishHimFreeze>();
    start(std::move(b));
}

}  // namespace rabbids
