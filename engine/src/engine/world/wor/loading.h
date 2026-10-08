#pragma once

#include <functional>
#include <vector>

#include "abi/loading.h"

// The world's level state loader as the gamecode drives it (loading::Interface, abi/loading.h; the
// exe's vtable 0xC8FF3C over the world's loader, PTR_DAT_00D32724 +0x4034..+0x4084): the states
// loaded (+0x406C, +0x4070), a request's load, the commit and the status.
//
// [I] Synchronous (docs/gameplay/flow/plan.md 2, package 1; docs/deviations.md): the exe loads on
// its loading thread and commits when allowed (0x60DE30), the status going 1 -> 2 -> 3 -> 4; here
// a request is served at once (status 4, committed) and the loader is idle again at the end of the
// world frame after the request's (frameEnd). A request whose state is loaded already (the direct start's, which asks
// for the boot's state with the session's kits) loads nothing: the kits are the tools' stand-in's
// (docs/deviations.md T10). Another state goes to the swap the host sets (setSwap); without one
// the load never ends (the status stays 1) and the error is logged.
namespace wor {

class Loading final : public loading::Interface {
public:
    // The state the boot loaded (0x45B830's DAT_00D9D408: "Loading wog/wol %#x..."), the one state
    // in the list
    void setBootState(u32 key) { states_ = {key}; }
    // The whole-session swap to another state: true when it's loaded (package 4)
    void setSwap(std::function<bool(u32 state)> swap) { swap_ = std::move(swap); }

    void zd_CommitAllow() override {}
    void zd_Request(const u32* keys, u32 count) override;
    void zd_Cancel(bool force) override;
    loading::zd_Status zd_StatusGet() override { return status_; }
    u32 zd_StateCountGet() override { return u32(states_.size()); }
    u32 zd_StateGet(u32 index) override { return index < states_.size() ? states_[index] : 0; }

    // [I] The end of the world's frame (0x603290): a committed load done, the loader idle
    void frameEnd();

private:
    std::vector<u32> states_;
    std::function<bool(u32)> swap_;
    loading::zd_Status status_ = loading::kIdle;
    u32 committedFrames_ = 0;  // the world frames' ends seen since the commit
};

}  // namespace wor
