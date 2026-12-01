#pragma once

// LoopbackTransport: a Transport that stays in the process, for unit tests (docs/after-finishing/coop.md 5.7). Any
// number of transports share one LoopbackNetwork, a table of the ports they listen on; a connect to
// {"loopback", port} reaches the transport that listens there. Packets arrive in order and are never lost, on every
// channel (a test that wants loss or delay wraps one end in a SimulatedLink). Nothing here touches a socket.
//
// Ours: the original has no network code of its own to mirror.

#include <deque>
#include <map>

#include "Network/Transport.h"

namespace Host::Network {

class LoopbackTransport;

// The shared table: which transport listens on which port.
class LoopbackNetwork {
public:
    LoopbackNetwork() = default;
    LoopbackNetwork(const LoopbackNetwork&) = delete;
    LoopbackNetwork& operator=(const LoopbackNetwork&) = delete;

private:
    friend class LoopbackTransport;
    std::map<uint16_t, LoopbackTransport*> listeners_;
    uint16_t nextPort_ = 41000;
};

class LoopbackTransport final : public Transport {
public:
    // The host name a connect to this transport uses.
    static constexpr const char* kHostName = "loopback";

    explicit LoopbackTransport(LoopbackNetwork& network);
    ~LoopbackTransport() override;

    bool listen(uint16_t port, uint32_t maxPeers, std::string* error) override;
    uint16_t listeningPort() const override { return listeningPort_; }
    PeerId connect(const Address& address, std::string* error) override;
    void disconnect(PeerId peer, uint32_t reason) override;
    bool send(PeerId peer, Channel channel, const uint8_t* data, size_t size, bool reliable) override;
    void poll(std::vector<Event>& events) override;
    void flush() override {}
    bool peerStatistics(PeerId peer, PeerStatistics& out) const override;
    void shutdown() override;
    const char* name() const override { return "loopback"; }

private:
    struct Link {
        LoopbackTransport* remote = nullptr;  // null once the other end is gone
        PeerId remotePeer = kInvalidPeer;
        PeerStatistics statistics;
    };

    PeerId addLink(LoopbackTransport* remote, PeerId remotePeer);
    void remoteClosed(PeerId peer, uint32_t reason);

    LoopbackNetwork& network_;
    uint16_t listeningPort_ = 0;
    uint32_t maxPeers_ = 0;
    PeerId nextPeer_ = 1;
    std::map<PeerId, Link> links_;
    std::deque<Event> inbox_;
};

}  // namespace Host::Network
