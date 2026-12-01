#pragma once

// zd_net_test's self-checks (`--self-check`): the framing and its refusal of bad packets, the loopback transport,
// the simulated link and its repeatability, the discovery interface (with the fake), the session's handshake and
// its refusals, a fuzz of the session with garbage packets, and the same session over real UDP on this machine.
// Each check prints a `NET-CHECK name=... result=ok|FAIL` line; the run ends with `NET-SELF-CHECK passed=N failed=M`.
// Ours. They need no game data and no second machine.

#include <string>

namespace Host::Tools::Net {

struct Checker {
    int passed = 0;
    int failed = 0;
    // Prints the line and counts it
    void check(bool ok, const std::string& name, const std::string& detail = "");
};

// NetChecks.cpp
void checkFraming(Checker& checker);
void checkLoopback(Checker& checker);
void checkSimulatedLink(Checker& checker);
void checkDiscovery(Checker& checker);
// NetSessionChecks.cpp
void checkHandshake(Checker& checker);
void checkSessionFuzz(Checker& checker);
void checkEnet(Checker& checker);

// 0 when every check passed.
int runSelfCheck();
// Announces a service through Bonjour and browses for it: 0 when it is found with its port and text.
int runBonjourCheck();

}  // namespace Host::Tools::Net
