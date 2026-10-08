#include "wor/loading.h"

#include "core/log.h"

namespace wor {

void Loading::zd_Request(const u32* keys, u32 count) {
    // 0x6E42D0 -> 0x610F30(keys, count, 1, 1): keys[0] the state, the rest the session's kits
    if (count == 0) return;
    const u32 state = keys[0];
    if (!states_.empty() && states_[0] == state) {
        // [I] The state is loaded: its kits are the tools' (docs/deviations.md T10), so nothing loads
        status_ = loading::kCommitted;
        committedFrames_ = 0;
        return;
    }
    if (swap_ && swap_(state)) {
        states_ = {state};
        status_ = loading::kCommitted;
        committedFrames_ = 0;
        return;
    }
    LOG_ERROR("loading: %08X: another level state can't be loaded yet (the session's swap)", state);
    status_ = loading::kLoading;
}

void Loading::zd_Cancel(bool) {
    // 0x6E41D0 (0x60E7A0 / 0x60E7D0)
    if (status_ != loading::kCommitted) status_ = loading::kIdle;
}

void Loading::frameEnd() {
    // [I] Committed for the rest of the request's frame and the next one, which the loading manager's
    // update sees it in; idle after that
    if (status_ != loading::kCommitted) return;
    if (committedFrames_++ > 0) {
        status_ = loading::kIdle;
        committedFrames_ = 0;
    }
}

}  // namespace wor
