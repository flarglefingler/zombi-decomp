#include "Rabbids/Behaviours/Player/behaviour_sleep.h"

#include "Rabbids/Library/class_registration.h"
#include "Rabbids/UserInterface/GamePad/MacroMap/app_macro_map.h"
#include "Rabbids/Flow/flow_log.h"
#include "Rabbids/Flow/GameFlow/game_flow.h"
#include "Rabbids/Save/SaveManager/save_manager.h"
#include "Rabbids/Flow/universe.h"
#include "Rabbids/Gameplay/Interactive/interactive_bed.h"
#include "Rabbids/UserInterface/Hud/hud.h"
#include "Rabbids/Library/interfaces.h"
#include "Rabbids/UserInterface/GamePad/DrcManager/drc_manager.h"
#include "Rabbids/Managers/game_manager.h"
#include "Rabbids/Player/PlayableActor/playable_actor.h"
#include "Rabbids/Player/PlayerManager/player_manager.h"

#include <cstdio>

namespace rabbids {

namespace {

// The actor's game player's controller (+0x328 -> +0x34), whose action set the sleep switches
// (0x10196A90)
PlayerManager* controllerOf(PlayableActor* actor) {
    Player* player = actor ? actor->player() : nullptr;
    return player ? player->controller : nullptr;
}

}  // namespace

InteractiveBed* BehaviourSleep::bed() const {
    // SCR_ObjRefResolve(+0xC) -> 0x100F45A0: the object's class-0x45 instances in rank order, the
    // first that is a rabbids::InteractiveBed (0x31DDF48F)
    OBJ* o = bed_ ? g_AIFunctionTable->SCR_ObjRefResolve(bed_) : nullptr;
    return o ? instanceOf<InteractiveBed>(o) : nullptr;
}

void BehaviourSleep::enter(bool) {
    // 0x100F81A0 (the DLL calls the game manager's HUD without testing it; in play there's one)
    if (Hud* hud = gameHud()) hud->fadeDisplay(1);  // 0x1012EC70(1)
    if (PlayerManager* c = controllerOf(actor_)) c->actionSetSet(3);  // 0x10196A90(3)
    time_ = 0;
    done_ = false;
    if (InteractiveBed* b = bed()) {
        b->onSet(false);        // +0x338
        b->cineApplySet(true);  // 0x1017CA40
    }
}

void BehaviourSleep::oneShot() {
    // 0x100F5150
    if (done_) return;
    done_ = true;
    InteractiveBed* b = bed();
    if (!b || !actor_) return;
    actor_->refill();  // (owner vt+0x12C) 0x1001E290

    // With the AI manager's DRC manager (+0x5C) and its application 0x18 (0x102AABF0): the current
    // place the macro map's shelter (0x10215A10(0x14))
    if (DRCManager* drc = DRCManager::instance())
        if (APPMacroMap* map = drc->macroMap()) map->shelterSet(20);
    Universe* u = Universe::instance();
    if (!u) return;
    SaveManager& saves = u->saves();  // (universe +0xA4)
    saves.snapshot();                 // 0x101C0020

    // The bed's resume state (0x101B1F40 on +0x320, with the object's vt+0xC) and the game flow's
    // map (+0x10CC -> +0xA8) kept (0x101BFC20), then the profile's save asked (0x101BE7D0)
    saves.resumeSet(b->resumeWog(), u->gameFlow().mapId());
    saves.requestProfileSave();
    FlowEvent e{FlowEvent::kNote};  // (tools: the flow's log, Rabbids/Flow/flow_log.h)
    std::snprintf(e.text, sizeof(e.text), "%s", "save: slept at a bed");
    flowLogAdd(e);
}

i32 BehaviourSleep::update(f32 dt, bool abort) {
    // 0x101030C0
    time_ = dt + time_;
    const Universe* u = Universe::instance();
    if (u && u->saves().savingProfile()) return kRunning;  // 0x101BD1F0
    if (!actor_) return kRunning;  // (owner vt+0x12C: the bed starts it on the player's actor)
    if (time_ < actor_->sleepTime()) return abort ? kAborted : kRunning;  // +0x384 m_SleepTime
    if (!done_) {
        oneShot();
        return kRunning;
    }

    // Done once the bed's cinematic is (0x1017C880), or without the bed
    InteractiveBed* b = bed();
    return b && !b->cineReady() ? kRunning : kDone;
}

i32 BehaviourSleep::stop(i32) {
    // 0x100FA230
    if (InteractiveBed* b = bed()) {
        b->cineApplySet(false);  // 0x1017CA60
        b->onSet(true);          // +0x338
    }

    if (PlayerManager* c = controllerOf(actor_)) c->actionSetSet(0);  // 0x10196A90(0)
    if (Hud* hud = gameHud()) hud->fadeDisplay(0);              // 0x1012EC70(0)
    return done_ ? kDone : kFailed;
}

}  // namespace rabbids
