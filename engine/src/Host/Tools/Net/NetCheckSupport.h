#pragma once

// What zd_net_test's self-checks share: a small seeded generator and a rig of sessions over one loopback network.
// Ours.

#include <memory>
#include <vector>

#include "Network/LoopbackTransport.h"
#include "Network/Session.h"

namespace Host::Tools::Net {

// splitmix64: the same sequence on every machine
class Random {
public:
    explicit Random(uint64_t seed) : state_(seed) {}
    uint64_t next() {
        state_ += 0x9E3779B97F4A7C15ull;
        uint64_t value = state_;
        value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
        value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
        return value ^ (value >> 31);
    }

private:
    uint64_t state_;
};

// One session and everything it has told its caller
struct Member {
    std::unique_ptr<Host::Network::Session> session;
    std::vector<Host::Network::SessionEvent> events;

    int count(Host::Network::SessionEventType type) const {
        int total = 0;
        for (const Host::Network::SessionEvent& event : events) total += event.type == type ? 1 : 0;
        return total;
    }
    const Host::Network::SessionEvent* first(Host::Network::SessionEventType type) const {
        for (const Host::Network::SessionEvent& event : events) {
            if (event.type == type) return &event;
        }
        return nullptr;
    }
    const Host::Network::SessionEvent* last(Host::Network::SessionEventType type) const {
        const Host::Network::SessionEvent* found = nullptr;
        for (const Host::Network::SessionEvent& event : events) found = event.type == type ? &event : found;
        return found;
    }
};

// Sessions on one in-memory network, updated together on a clock the rig owns
class SessionRig {
public:
    Host::Network::LoopbackNetwork network;
    uint64_t nowMilliseconds = 0;

    static Host::Network::SessionIdentity identity(const char* name);
    Member& add(const Host::Network::SessionIdentity& identity);
    // A session already hosting on a fixed port
    Member& startHost(const Host::Network::SessionIdentity& identity, uint16_t port);
    // A session that has joined the host at `port` (the answer comes with pump())
    Member& startGuest(const Host::Network::SessionIdentity& identity, uint16_t port);
    // Updates every member `rounds` times, 10 ms apart
    void pump(int rounds = 8);

private:
    std::vector<std::unique_ptr<Member>> members_;
};

}  // namespace Host::Tools::Net
