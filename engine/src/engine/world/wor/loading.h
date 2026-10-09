#pragma once

#include <functional>
#include <vector>

#include "abi/loading.h"

// The world's level state loader as the gamecode drives it (loading::Interface, abi/loading.h; the
// exe's vtable 0xC8FF3C over the world's loader, PTR_DAT_00D32724 +0x4034..+0x4084): the states
// loaded (+0x406C, +0x4070), a request's load, the commit and the status.
//
// [I] Synchronous (docs/gameplay/flow/plan.md 2, packages 1 and 4; docs/deviations.md T74, T80): the
// exe loads on its loading thread keeping the current worlds and commits when allowed (0x60DE30),
// the status going 1 -> 2 -> 3 -> 4. Here a request whose state is loaded already (the direct
// start's, which asks for the boot's state with the session's kits) loads nothing and is committed
// at once: the kits are the tools' stand-ins (docs/deviations.md T10). Another state is loaded at
// once (status 2, nothing read yet: the current worlds kept), and the commit's permission (vt+0xC)
// commits it through the swap the host sets (setSwap: the worlds the new state doesn't name
// dropped, its slot-0 worlds added); without one, or when the swap fails, the load never ends (the
// status stays 1) and the error is logged. A committed load is idle again at the end of the world
// frame after the commit's (frameEnd).
namespace wor {

class Loading final : public loading::Interface {
public:
    // The state the boot loaded (0x45B830's DAT_00D9D408: "Loading wog/wol %#x..."), the one state
    // in the list
    void setBootState(u32 key) { states_ = {key}; }
    // The commit to another state (0x60DE30): true when it's swapped in
    void setSwap(std::function<bool(u32 state)> swap) { swap_ = std::move(swap); }
    // A host with a live frame loop may prepare a requested state off-thread. The loader keeps
    // status 1 until ready says its scene and collision are built; headless tools leave this unset.
    void setPrepare(std::function<void(u32)> begin, std::function<bool(u32)> ready) {
        begin_ = std::move(begin);
        ready_ = std::move(ready);
    }

    // vt+0xC (0x6E4200): the loaded state committed (+0x407C = 1; here at once)
    void zd_CommitAllow() override;
    void zd_Request(const u32* keys, u32 count) override;
    void zd_Cancel(bool force) override;
    loading::zd_Status zd_StatusGet() override { return status_; }
    u32 zd_StateCountGet() override { return u32(states_.size()); }
    u32 zd_StateGet(u32 index) override { return index < states_.size() ? states_[index] : 0; }

    // [I] The end of the world's frame (0x603290): a committed load done, the loader idle
    void frameEnd();

private:
    std::vector<u32> states_;
    u32 pending_ = 0;  // the state loaded, waiting for the commit (+0x4034)
    std::function<bool(u32)> swap_;
    std::function<void(u32)> begin_;
    std::function<bool(u32)> ready_;
    loading::zd_Status status_ = loading::kIdle;
    u32 committedFrames_ = 0;  // the world frames' ends seen since the commit
};

}  // namespace wor
