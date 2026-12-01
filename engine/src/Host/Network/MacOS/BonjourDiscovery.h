#pragma once

// BonjourDiscovery: Discovery over Bonjour, macOS's own multicast DNS (`dns_sd`, built into the system, nothing to
// install). announce() registers a `_zombi-coop._udp` service with the port and a text record; browse() finds the
// others, resolves each to a host and an IPv4 address and reports it as a Found event. The calls are non-blocking:
// poll() services the sockets `dns_sd` gives and takes whatever answered.
//
// A packaged app on macOS 15 and later also needs `NSBonjourServices` (this service type) and
// `NSLocalNetworkUsageDescription` in its Info.plist; a tool started from Terminal does not.
//
// Ours: the original has no network code of its own to mirror.

#include <memory>

#include "Network/Discovery.h"

namespace Host::Network {

struct BonjourState;

class BonjourDiscovery final : public Discovery {
public:
    BonjourDiscovery();
    ~BonjourDiscovery() override;
    BonjourDiscovery(const BonjourDiscovery&) = delete;
    BonjourDiscovery& operator=(const BonjourDiscovery&) = delete;

    bool announce(const ServiceInfo& service, std::string* error) override;
    void withdraw() override;
    bool browse(std::string* error) override;
    void stopBrowsing() override;
    void poll(std::vector<DiscoveryEvent>& events) override;
    const char* name() const override { return "bonjour"; }

private:
    std::unique_ptr<BonjourState> state_;
};

}  // namespace Host::Network
