#include "World/Loading.h"

#include "Gear/Logging/Log.h"

namespace LyN::World {

void Loading::request(const u32* keys, u32 count) {
    // 0x6E42D0 -> 0x610F30(keys, count, 1, 1): keys[0] the state, the rest the session's kits
    if (count == 0) return;
    if (requested_) requested_(keys[0]);
    if (kits_ && count > 1) kits_(keys + 1, count - 1);
    const u32 state = keys[0];
    if (!states_.empty() && states_[0] == state) {
        // [I] The state is loaded: its kits are the tools' (docs/deviations.md T10), so nothing loads
        status_ = loading::kCommitted;
        committedFrames_ = 0;
        return;
    }

    // [I] Another state: loaded at once, the current worlds kept until the commit
    if (!swap_) {
        Gear::logCoded("WORld", Gear::Severity::Error, 9001,
                       "level state $k%08X: another level state can't be loaded (no swap)", state);
        status_ = loading::kLoading;
        return;
    }

    pending_ = state;
    if (begin_) {
        begin_(state);
        status_ = loading::kLoading;
    } else {
        status_ = loading::kLoaded;
    }
}

void Loading::commitAllow() {
    // 0x6E4200 -> the commit (0x60DE30): the swap
    if (status_ != loading::kLoaded) return;
    const u32 state = pending_;
    if (commitStep_) status_ = loading::kCommitting;
    if (!swap_(state)) {
        if (commitStep_ && commitPending_ && commitPending_()) return;
        Gear::logCoded("WORld", Gear::Severity::Error, 9002, "level state $k%08X: the swap failed", state);
        status_ = loading::kLoading;
        return;
    }

    finishCommit();
}

void Loading::finishCommit() {
    const u32 state = pending_;
    pending_ = 0;
    states_ = {state};
    status_ = loading::kCommitted;
    committedFrames_ = 0;
}

void Loading::cancel(bool) {
    // 0x6E41D0 (0x60E7A0 / 0x60E7D0)
    if (status_ != loading::kCommitted && status_ != loading::kCommitting) {
        status_ = loading::kIdle;
        pending_ = 0;
    }
}

void Loading::frameEnd() {
    if (status_ == loading::kCommitting && commitStep_) {
        if (commitStep_()) finishCommit();
        return;
    }

    if (status_ == loading::kLoading && ready_ && ready_(pending_)) {
        status_ = loading::kLoaded;
        return;
    }

    // [I] Committed for the rest of the request's frame and the next one, which the loading manager's
    // update sees it in; idle after that
    if (status_ != loading::kCommitted) return;
    if (committedFrames_++ > 0) {
        status_ = loading::kIdle;
        committedFrames_ = 0;
    }
}

}  // namespace LyN::World
