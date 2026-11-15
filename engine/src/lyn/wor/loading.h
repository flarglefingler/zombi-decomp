#pragma once

#include <functional>
#include <vector>

#include "abi/loading.h"

// The world's level state loader as the gamecode drives it (loading::Interface, abi/loading.h; the
// exe's vtable 0xC8FF3C over the world's loader, PTR_DAT_00D32724 +0x4034..+0x4084): the states
// loaded (+0x406C, +0x4070), a request's load, the commit and the status.
//
// The exe loads on its loading thread keeping the current worlds and commits when allowed
// (0x60DE30), its status going 1 -> 2 -> 3 -> 4. The live host prepares scene and collision on a
// worker and takes new objects in with a 5 ms/frame budget; headless tools keep their synchronous
// path for reproducible regressions (docs/deviations.md T80). A request for the already loaded
// boot state commits at once; the kits are the tools' stand-ins (T10). The host's swap drops worlds
// the new state doesn't name and adds its slot-0 worlds. A committed load is idle again at the end
// of the world frame after the commit's (frameEnd).
namespace wor {

class Loading final : public loading::Interface {
public:
    // The state the boot loaded (0x45B830's DAT_00D9D408: "Loading wog/wol %#x..."), the one state
    // in the list
    void setBootState(u32 key) { states_ = {key}; }

    // The commit to another state (0x60DE30): true when it's swapped in
    void setSwap(std::function<bool(u32 state)> swap) { swap_ = std::move(swap); }

    // When a live host creates the world's objects in bounded frame slices, swap returns false
    // while the commit is in progress and this callback advances the next slice.
    void setCommitStep(std::function<bool()> step, std::function<bool()> pending) {
        commitStep_ = std::move(step);
        commitPending_ = std::move(pending);
    }

    // A host with a live frame loop may prepare a requested state off-thread. The loader keeps
    // status 1 until ready says its scene and collision are built; headless tools leave this unset.
    void setPrepare(std::function<void(u32)> begin, std::function<bool(u32)> ready) {
        begin_ = std::move(begin);
        ready_ = std::move(ready);
    }

    // The session's kits of a request (its keys after the state's: the character and voice kits'
    // level states), handed to the host as it receives them. [I] The loader doesn't load the kits'
    // worlds (T10): the host takes in what the gamecode reads of them (the voice kit's sound bank
    // object)
    void setKits(std::function<void(const u32* kits, u32 count)> kits) { kits_ = std::move(kits); }

    // Every request's state (keys[0]), handed to the host before it's loaded
    void setRequested(std::function<void(u32 state)> requested) { requested_ = std::move(requested); }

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
    std::function<void(const u32*, u32)> kits_;
    std::function<void(u32)> requested_;
    std::function<bool()> commitStep_;
    std::function<bool()> commitPending_;
    std::function<void(u32)> begin_;
    std::function<bool(u32)> ready_;
    loading::zd_Status status_ = loading::kIdle;
    u32 committedFrames_ = 0;  // the world frames' ends seen since the commit
    void finishCommit();
};

}  // namespace wor
