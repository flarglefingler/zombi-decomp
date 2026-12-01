#pragma once

// The scripted two-process run of zd_net_test (`--host PORT` and `--join ADDR:PORT`): a host and a guest join over
// real UDP, each streams a fake state (one unreliable packet a frame) and a few reliable events to the other, then
// both say how it went in coded `NET-*` lines that tools/check_net_transport.py reads. Ours.

#include <cstdint>
#include <string>

#include "Network/Session.h"
#include "Network/SimulatedLink.h"

namespace Host::Tools::Net {

struct ScenarioOptions {
    bool host = false;
    std::string address = "127.0.0.1";  // join: the host to reach
    uint16_t port = 0;                  // host: 0 picks a free port; join: the host's
    int frames = 200;                   // state packets each side sends
    int frameMilliseconds = 10;         // the length of a frame (and of a simulated-link tick)
    int eventEvery = 20;                // a reliable event every this many frames
    int timeoutSeconds = 30;            // the whole run
    bool simulate = false;
    Host::Network::SimulatedLinkConfig simulation;
    // what a session identity says: the tests set these to make a mismatch
    uint8_t fingerprintByte = 0x5A;
    uint16_t protocolVersion = Host::Network::kProtocolVersion;
    uint64_t buildId = 1;
    std::string playerName;
};

// 0 when the run passed, 1 when it ran and something was wrong, 2 on a setup error, 3 when the host refused the join.
int runScenario(const ScenarioOptions& options);

}  // namespace Host::Tools::Net
