#pragma once

// Discovery: finding a game on the local network (docs/after-finishing/coop.md 5.4). A host announces a small
// record (a name, a port, a few text fields) and a guest browses for the records on the network, each arriving
// as a Found event with a ready address and later a Lost event when it goes. A join by address always works too
// (Tailscale and LAN are just addresses); discovery only saves typing one.
//
// An interface, so the game and the tests do not depend on how it is done: MacOS/BonjourDiscovery.h is Bonjour
// (`dns_sd`, built into macOS) and FakeDiscovery.h an in-memory one for tests.
//
// Ours: the original has no network code of its own to mirror.

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Host::Network {

// The Bonjour service type: the co-op transport is UDP.
constexpr const char* kDiscoveryServiceType = "_zombi-coop._udp";
// A text record holds at most this many bytes in all (a Bonjour record fits in about 1,300)
constexpr size_t kMaxDiscoveryTextBytes = 400;

struct ServiceInfo {
    std::string name;     // what the host calls the game ("Sam's game")
    std::string address;  // Found: the IPv4 address to join (ignored when announcing)
    uint16_t port = 0;
    // a few short fields: "version", "players", "save"
    std::map<std::string, std::string> text;
};

enum class DiscoveryEventType : uint8_t { Found, Lost };

struct DiscoveryEvent {
    DiscoveryEventType type = DiscoveryEventType::Found;
    ServiceInfo service;  // Lost: only the name is set
};

class Discovery {
public:
    virtual ~Discovery() = default;

    // Makes this machine visible as a game; announcing again replaces the record.
    virtual bool announce(const ServiceInfo& service, std::string* error) = 0;
    virtual void withdraw() = 0;

    // Starts listening for games; a game that is already there comes as a Found event too.
    virtual bool browse(std::string* error) = 0;
    virtual void stopBrowsing() = 0;

    // What was found and lost since the last call, appended to `events`. Never blocks.
    virtual void poll(std::vector<DiscoveryEvent>& events) = 0;

    virtual const char* name() const = 0;
};

// Shared by the Windows and macOS lobbies. Poll also pumps host announcements.
std::unique_ptr<Discovery> makeLanDiscovery();

// The size of a record's text fields as they go on the wire: each is a length byte and "key=value".
inline size_t discoveryTextBytes(const std::map<std::string, std::string>& text) {
    size_t total = 0;
    for (const auto& field : text) total += 1 + field.first.size() + 1 + field.second.size();
    return total;
}

}  // namespace Host::Network
