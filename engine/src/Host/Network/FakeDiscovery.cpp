#include "Network/FakeDiscovery.h"

namespace Host::Network {

FakeDiscovery::FakeDiscovery(FakeDiscoveryBoard& board, const std::string& address)
    : board_(board), address_(address) {}

FakeDiscovery::~FakeDiscovery() { withdraw(); }

bool FakeDiscovery::announce(const ServiceInfo& service, std::string* error) {
    if (service.name.empty() || service.port == 0) {
        if (error) *error = "a service needs a name and a port";
        return false;
    }
    if (discoveryTextBytes(service.text) > kMaxDiscoveryTextBytes) {
        if (error) *error = "the text record is too large";
        return false;
    }
    withdraw();
    ServiceInfo stored = service;
    stored.address = address_;
    board_.services[service.name] = stored;
    announcedName_ = service.name;
    ++board_.revision;
    return true;
}

void FakeDiscovery::withdraw() {
    if (announcedName_.empty()) return;
    board_.services.erase(announcedName_);
    announcedName_.clear();
    ++board_.revision;
}

bool FakeDiscovery::browse(std::string* error) {
    browsing_ = true;
    seen_.clear();
    return true;
}

void FakeDiscovery::stopBrowsing() {
    browsing_ = false;
    seen_.clear();
}

void FakeDiscovery::poll(std::vector<DiscoveryEvent>& events) {
    if (!browsing_) return;
    // what appeared or changed
    for (const auto& entry : board_.services) {
        const auto known = seen_.find(entry.first);
        const bool changed = known == seen_.end() || known->second.port != entry.second.port ||
                             known->second.address != entry.second.address || known->second.text != entry.second.text;
        if (!changed) continue;
        DiscoveryEvent event;
        event.type = DiscoveryEventType::Found;
        event.service = entry.second;
        events.push_back(std::move(event));
        seen_[entry.first] = entry.second;
    }
    // what went
    for (auto known = seen_.begin(); known != seen_.end();) {
        if (board_.services.count(known->first) != 0) {
            ++known;
            continue;
        }
        DiscoveryEvent event;
        event.type = DiscoveryEventType::Lost;
        event.service.name = known->first;
        events.push_back(std::move(event));
        known = seen_.erase(known);
    }
}

}  // namespace Host::Network
