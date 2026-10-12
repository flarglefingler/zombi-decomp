// The player manager's cinematic list and current event (DLL 0x10289660..0x102898F0).

#include "rabbids/player/player_manager.h"

#include <algorithm>

#include "rabbids/flow/game_flow.h"
#include "rabbids/scripts/activator_event.h"

namespace rabbids {

bool PlayerManager::cinematicCanStart(const ActivatorEvent* candidate) const {
    // 0x10288E40: a current cinematic blocks a new one of equal or lower
    // priority. A kind-0 event never asks this question (0x1014DBF0).
    return !cinematicCurrent_ || (candidate && candidate->priority() > cinematicCurrent_->priority());
}

void PlayerManager::cinematicAdd(ActivatorEvent* event) {
    // 0x102896C0: no duplicate in the list.
    if (event && std::find(cinematicList_.begin(), cinematicList_.end(), event) == cinematicList_.end())
        cinematicList_.push_back(event);
}

void PlayerManager::cinematicSet(ActivatorEvent* event) {
    // 0x10289660 first cancels the old current event, then replaces it.
    if (cinematicCurrent_ && cinematicCurrent_ != event) {
        ActivatorEvent* old = cinematicCurrent_;
        cinematicCurrent_ = nullptr;
        old->zd_Cancel();
    }
    cinematicCurrent_ = event;
    cinematicRefresh(event);
}

void PlayerManager::cinematicRemove(ActivatorEvent* event) {
    if (cinematicCurrent_ == event) {
        // 0x10289730: event 6 leaves the whole state-6 branch.
        cinematicCurrent_ = nullptr;
        event->zd_Cancel();
        cinematicRefresh(nullptr);
    }
    // 0x102897D0: erase one kind-0 event, retaining list order.
    std::erase(cinematicList_, event);
}

void PlayerManager::cinematicRefresh(ActivatorEvent* event) {
    // 0x102898F0 refreshes only the current event. 0x10288AD0 lays out
    // FIRe's players from the current event and the background list.
    if (event && event != cinematicCurrent_) return;
    bool hide = cinematicCurrent_ && cinematicCurrent_->playing() && cinematicCurrent_->hideHUD();
    if (!hide)
        for (const ActivatorEvent* entry : cinematicList_)
            if (entry && entry->hideHUD()) { hide = true; break; }
    if (zd_GameFlow* flow = zd_GameFlow::instance()) flow->firePlayersSet(hide ? 0x240u : 0x3F7u);
}

}  // namespace rabbids
