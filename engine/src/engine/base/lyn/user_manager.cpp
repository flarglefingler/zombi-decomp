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
    users_.erase(std::remove_if(users_.begin(), users_.end(), [&](const auto& u) { return u.first == user; }), users_.end());
}

void UserManager::objectPassEnd() {
    // 0x4632E0: every listener with event 0x2000, in list order (a listener added meanwhile is
    // called too: the count is read again each step)
    dispatching_ = true;
    for (size_t i = 0; i < users_.size(); i++)
        if (users_[i].second & kObjectPassEnd) users_[i].first->zd_ObjectPassEnd();
    dispatching_ = false;
    const std::vector<zd_LyNUser*> removed = std::move(removed_);
    removed_.clear();
    for (zd_LyNUser* u : removed) zd_UserRemove(u);
}

}  // namespace lyn
