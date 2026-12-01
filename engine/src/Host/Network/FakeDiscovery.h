#pragma once

// FakeDiscovery: a Discovery that stays in the process, for tests. Every FakeDiscovery on the same
// FakeDiscoveryBoard sees the others' announcements, as machines on one network would.
//
// Ours: the original has no network code of its own to mirror.

#include "Network/Discovery.h"

namespace Host::Network {

// The shared "network": the announcements in force, by name
struct FakeDiscoveryBoard {
    std::map<std::string, ServiceInfo> services;
    // bumped on every change, so a browser notices
    uint64_t revision = 0;
};

class FakeDiscovery final : public Discovery {
public:
    // `address` is what a browser is told for this machine's announcement
    FakeDiscovery(FakeDiscoveryBoard& board, const std::string& address);
    ~FakeDiscovery() override;

    bool announce(const ServiceInfo& service, std::string* error) override;
    void withdraw() override;
    bool browse(std::string* error) override;
    void stopBrowsing() override;
    void poll(std::vector<DiscoveryEvent>& events) override;
    const char* name() const override { return "fake"; }

private:
    FakeDiscoveryBoard& board_;
    std::string address_;
    std::string announcedName_;
    bool browsing_ = false;
    std::map<std::string, ServiceInfo> seen_;
};

}  // namespace Host::Network
