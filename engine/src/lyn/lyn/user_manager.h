#pragma once

#include <utility>
#include <vector>

#include "abi/lyn_user_manager.h"

// The engine's LyNUserManagerInterface (abi/lyn_user_manager.h; the exe's
// LyNUserManagerImplementation, 0x463110): the frame's listeners, {listener, events} in the order
// they came in (+8 the list, +0xC its count), and the calls of an event's listeners at its point
// in the frame.
namespace lyn {

class UserManager final : public LyNUserManagerInterface {
public:
    void zd_UserAdd(zd_LyNUser* user, u32 events) override;
    void zd_UserRemove(zd_LyNUser* user) override;

    // Events 4 and 8, either side of the world's reinit (wor::Objects::worldFrameEnd; 0x463490 / 0x4639E0).
    void worldReinitBegin();
    void worldReinitEnd();

    // Event 0x2000, at the end of the object pass (wor::Objects::pass; 0x4632E0).
    void objectPassEnd();

    // Event 0x1000000, at the end of the frame's preparation (wor::Objects::prepare; 0x463950).
    void prepareEnd();

    // Event 0x8000000, a modifier destroyed (wor::Objects::flush's deletions; 0x63E9F0 -> 0x463F10).
    void modifierDestroyed(zd_MDF* modifier);

private:
    // 0x4632E0 / 0x463950: the listeners with the event, each its call (the count read again each
    // step), then the ones taken out meanwhile removed (0x463260)
    template <typename Call>
    void dispatch(u32 event, Call call);

    std::vector<std::pair<zd_LyNUser*, u32>> users_;
    bool dispatching_ = false;          // +0x40
    std::vector<zd_LyNUser*> removed_;  // +0x18: taken out after the calls (0x463260)
};

}  // namespace lyn
