// zd_net_test: the co-op transport's test tool (docs/after-finishing/coop.md 5.4 and 5.7). Ours; it needs no game data.
//
//   zd_net_test --self-check                  the unit checks (framing, loopback, simulated link, handshake, fuzz, ENet)
//   zd_net_test --host PORT [options]         the host of a scripted run over real UDP (PORT 0 picks a free one)
//   zd_net_test --join ADDRESS:PORT [options] the guest of it
//   zd_net_test --bonjour                     announce and browse through Bonjour on this Mac (not in the checks)
//
// Options of --host and --join:
//   --sim latency_ms=..,jitter_ms=..,loss=..,dup=..,seed=..   the simulated link on what this side sends
//   --frames N --frame-ms N --event-every N --timeout-seconds N
//   --fingerprint-byte N --protocol-version N --build-id N --name TEXT     what the handshake says (to test refusals)
// Output: coded NET-* lines (NetScenario.cpp, NetChecks.cpp); the exit status is 0 when the run passed.

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "Tools/Net/NetChecks.h"
#include "Tools/Net/NetScenario.h"

namespace {

using namespace Host::Tools::Net;

int usage(const char* program) {
    std::fprintf(stderr,
                 "usage: %s --self-check | --bonjour | --host PORT [options] | --join ADDRESS:PORT [options]\n"
                 "options: --sim SPEC --frames N --frame-ms N --event-every N --timeout-seconds N\n"
                 "         --fingerprint-byte N --protocol-version N --build-id N --name TEXT\n",
                 program);
    return 2;
}

bool readNumber(const char* text, long& out) {
    char* end = nullptr;
    out = std::strtol(text, &end, 0);
    return end != text && *end == '\0';
}

}  // namespace

int main(int argc, char** argv) {
    ScenarioOptions options;
    bool selfCheck = false;
    bool bonjour = false;
    bool scenario = false;
    for (int index = 1; index < argc; ++index) {
        const std::string argument = argv[index];
        const char* value = index + 1 < argc ? argv[index + 1] : nullptr;
        long number = 0;
        if (argument == "--self-check") {
            selfCheck = true;
        } else if (argument == "--bonjour") {
            bonjour = true;
        } else if (value == nullptr) {
            return usage(argv[0]);
        } else if (argument == "--host" && readNumber(value, number) && number >= 0 && number <= 65535) {
            options.host = true;
            options.port = static_cast<uint16_t>(number);
            scenario = true;
            ++index;
        } else if (argument == "--join") {
            const std::string target = value;
            const size_t colon = target.rfind(':');
            if (colon == std::string::npos || !readNumber(target.c_str() + colon + 1, number) || number <= 0 ||
                number > 65535) {
                return usage(argv[0]);
            }
            options.address = target.substr(0, colon);
            options.port = static_cast<uint16_t>(number);
            scenario = true;
            ++index;
        } else if (argument == "--sim") {
            std::string error;
            if (!Host::Network::parseSimulatedLinkConfig(value, options.simulation, &error)) {
                std::fprintf(stderr, "--sim: %s\n", error.c_str());
                return 2;
            }
            options.simulate = true;
            ++index;
        } else if (argument == "--name") {
            options.playerName = value;
            ++index;
        } else if (readNumber(value, number) && number >= 0) {
            if (argument == "--frames") {
                options.frames = static_cast<int>(number);
            } else if (argument == "--frame-ms" && number > 0) {
                options.frameMilliseconds = static_cast<int>(number);
            } else if (argument == "--event-every" && number > 0) {
                options.eventEvery = static_cast<int>(number);
            } else if (argument == "--timeout-seconds" && number > 0) {
                options.timeoutSeconds = static_cast<int>(number);
            } else if (argument == "--fingerprint-byte" && number < 256) {
                options.fingerprintByte = static_cast<uint8_t>(number);
            } else if (argument == "--protocol-version" && number < 65536) {
                options.protocolVersion = static_cast<uint16_t>(number);
            } else if (argument == "--build-id") {
                options.buildId = static_cast<uint64_t>(number);
            } else {
                return usage(argv[0]);
            }
            ++index;
        } else {
            return usage(argv[0]);
        }
    }
    if (selfCheck) return runSelfCheck();
    if (bonjour) return runBonjourCheck();
    if (scenario) return runScenario(options);
    return usage(argv[0]);
}
