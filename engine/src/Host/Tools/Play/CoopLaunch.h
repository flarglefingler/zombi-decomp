#pragma once

#include <functional>
#include <memory>
#include <string>

#include "Gear/Types.h"

namespace Host::Network {
class CoopSession;
}

// CoopLaunch: how a run asks for a co-op session and waits for it (docs/after-finishing/coop.md 5.7 and 12), for the headless
// mode and the window's --play path alike. `--coop-host PORT[,NAME]` (port 0 picks one) or `--coop-join ADDRESS:PORT[,NAME]`,
// and `--coop-sim latency_ms=..,loss=..,seed=..` for the simulated link under the session. start() makes the session, waits
// for the handshake (a host: the first guest; a guest: the answer and the host's package), and a guest puts the package in
// its slot of the host's campaign and continues from it. Ours.
namespace Host::Tools {

struct CoopLaunch {
    bool host = false;
    bool join = false;
    u16 port = 0;
    std::string address;
    std::string name = "player";
    std::string simulation;
    bool wallClock = false;  // the session's clock is the wall clock (a window, a paced run)

    bool enabled() const { return host || join; }

    // One option and its value; false with the reason in `error` for a bad one. Other options: false and no error
    bool parse(const std::string& option, const std::string& value, std::string* error);

    // The session, up: 0 or the exit status of a failure. `continueSlot` is the host's save slot (its package) or, for a guest,
    // the slot it continues from once the package is written. `say` takes the lines the wait reports.
    int start(std::unique_ptr<Network::CoopSession>& session, int& continueSlot,
              const std::function<void(const std::string&)>& say) const;
};

}  // namespace Host::Tools
