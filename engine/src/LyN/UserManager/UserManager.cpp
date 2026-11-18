#include "UserManager/UserManager.h"

#include <algorithm>

namespace LyN::UserManager {

void UserManager::userAdd(LyNUser* user, u32 events) {
    // 0x464180: a listener already in gets the new events; otherwise it goes at the end
    for (auto& entry : users_) {
        if (entry.first == user) {
            entry.second = events;
            return;
        }
    }

    users_.push_back({user, events});
}

void UserManager::userRemove(LyNUser* user) {
    // 0x4642E0: while the listeners are being called, noted and done after (0x463260)
    if (dispatching_) {
        removed_.push_back(user);
        return;
    }

    users_.erase(std::remove_if(users_.begin(), users_.end(), [&](const auto& entry) { return entry.first == user; }),
                 users_.end());
}

template <typename Call>
void UserManager::dispatch(u32 event, Call call) {
    // Every listener with the event, in list order (a listener added meanwhile is called too: the
    // count is read again each step)
    dispatching_ = true;
    for (size_t i = 0; i < users_.size(); i++) {
        if (users_[i].second & event) call(users_[i].first);
    }

    dispatching_ = false;

    const std::vector<LyNUser*> removed = std::move(removed_);
    removed_.clear();
    for (LyNUser* user : removed) userRemove(user);
}

void UserManager::worldReinitBegin() {
    // 0x463490: event 4
    dispatch(kWorldReinitBegin, [](LyNUser* user) { user->worldReinitBegin(); });
}

void UserManager::worldReinitEnd() {
    // 0x4639E0: event 8
    dispatch(kWorldReinitEnd, [](LyNUser* user) { user->worldReinitEnd(); });
}

void UserManager::objectPassEnd() {
    // 0x4632E0: event 0x2000
    dispatch(kObjectPassEnd, [](LyNUser* user) { user->objectPassEnd(); });
}

void UserManager::prepareEnd() {
    // 0x463950: event 0x1000000
    dispatch(kPrepareEnd, [](LyNUser* user) { user->prepareEnd(); });
}

void UserManager::modifierDestroyed(MDF* modifier) {
    // 0x463F10: event 0x8000000, with the modifier
    dispatch(kModifierDestroyed, [&](LyNUser* user) { user->modifierDestroyed(modifier); });
}

}  // namespace LyN::UserManager
