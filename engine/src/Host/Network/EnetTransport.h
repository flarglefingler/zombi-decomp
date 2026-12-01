#pragma once

// EnetTransport: the Transport over ENet 1.3.18 (MIT, UDP with reliable and unreliable channels; the pin is in
// Network.cmake). One ENet host serves both ways: listen() lets peers connect, connect() reaches out, and a
// transport can do either or both. ENet's header stays in EnetTransport.cpp.
//
// Ours: the original has no network code of its own to mirror (docs/after-finishing/coop.md 3.4).

#include <memory>

#include "Network/Transport.h"

namespace Host::Network {

class EnetTransport final : public Transport {
public:
    EnetTransport();
    ~EnetTransport() override;
    EnetTransport(const EnetTransport&) = delete;
    EnetTransport& operator=(const EnetTransport&) = delete;

    bool listen(uint16_t port, uint32_t maxPeers, std::string* error) override;
    uint16_t listeningPort() const override;
    PeerId connect(const Address& address, std::string* error) override;
    void disconnect(PeerId peer, uint32_t reason) override;
    bool send(PeerId peer, Channel channel, const uint8_t* data, size_t size, bool reliable) override;
    void poll(std::vector<Event>& events) override;
    void flush() override;
    bool peerStatistics(PeerId peer, PeerStatistics& out) const override;
    void shutdown() override;
    const char* name() const override { return "enet"; }

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace Host::Network
