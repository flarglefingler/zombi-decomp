#include "lyn/user_manager.h"

#include <algorithm>

namespace lyn {

void UserManager::zd_UserAdd(zd_LyNUser* user, u32 events) {
    // 0x464180: a listener already in gets the new events; otherwise it goes at the end
    for (auto& u : users_) {
        if (u.first == user) {
            u.second = events;
            return;
        }
    }

    users_.push_back({user, events});
}

void UserManager::zd_UserRemove(zd_LyNUser* user) {
    // 0x4642E0: while the listeners are being called, noted and done after (0x463260)
    if (dispatching_) {
        removed_.push_back(user);
        return;
    }

    users_.erase(std::remove_if(users_.begin(), users_.end(), [&](const auto& u) { return u.first == user; }),
                 users_.end());
}

template <typename Call>
void UserManager::dispatch(u32 event, Call call) {
    // Every listener with the event, in list order (a listener added meanwhile is called too: the
    // count is read again each step)
    dispatching_ = true;
    for (size_t i = 0; i < users_.size(); i++)
        if (users_[i].second & event) call(users_[i].first);
    dispatching_ = false;
    const std::vector<zd_LyNUser*> removed = std::move(removed_);
    removed_.clear();
    for (zd_LyNUser* u : removed) zd_UserRemove(u);
}

void UserManager::worldReinitBegin() {
    // 0x463490: event 4
    dispatch(kWorldReinitBegin, [](zd_LyNUser* u) { u->zd_WorldReinitBegin(); });
}

void UserManager::worldReinitEnd() {
    // 0x4639E0: event 8
    dispatch(kWorldReinitEnd, [](zd_LyNUser* u) { u->zd_WorldReinitEnd(); });
}

void UserManager::objectPassEnd() {
    // 0x4632E0: event 0x2000
    dispatch(kObjectPassEnd, [](zd_LyNUser* u) { u->zd_ObjectPassEnd(); });
}

void UserManager::prepareEnd() {
    // 0x463950: event 0x1000000
    dispatch(kPrepareEnd, [](zd_LyNUser* u) { u->zd_PrepareEnd(); });
}

void UserManager::modifierDestroyed(zd_MDF* modifier) {
    // 0x463F10: event 0x8000000, with the modifier
    dispatch(kModifierDestroyed, [&](zd_LyNUser* u) { u->zd_ModifierDestroyed(modifier); });
}

}  // namespace lyn
