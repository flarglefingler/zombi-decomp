#include "Network/LoopbackTransport.h"

namespace Host::Network {

LoopbackTransport::LoopbackTransport(LoopbackNetwork& network) : network_(network) {}

LoopbackTransport::~LoopbackTransport() { shutdown(); }

bool LoopbackTransport::listen(uint16_t port, uint32_t maxPeers, std::string* error) {
    if (listeningPort_ != 0) {
        if (error) *error = "already listening";
        return false;
    }
    if (port == 0) {
        while (network_.listeners_.count(network_.nextPort_) != 0) ++network_.nextPort_;
        port = network_.nextPort_++;
    }
    if (network_.listeners_.count(port) != 0) {
        if (error) *error = "port " + std::to_string(port) + " is in use";
        return false;
    }
    network_.listeners_[port] = this;
    listeningPort_ = port;
    maxPeers_ = maxPeers;
    return true;
}

PeerId LoopbackTransport::addLink(LoopbackTransport* remote, PeerId remotePeer) {
    const PeerId peer = nextPeer_++;
    Link& link = links_[peer];
    link.remote = remote;
    link.remotePeer = remotePeer;
    Event connected;
    connected.type = EventType::Connected;
    connected.peer = peer;
    inbox_.push_back(connected);
    return peer;
}

PeerId LoopbackTransport::connect(const Address& address, std::string* error) {
    const auto found = network_.listeners_.find(address.port);
    if (address.host != kHostName || found == network_.listeners_.end()) {
        if (error) *error = "nothing listens at " + address.host + ":" + std::to_string(address.port);
        return kInvalidPeer;
    }
    LoopbackTransport* host = found->second;
    if (host->links_.size() >= host->maxPeers_) {
        if (error) *error = "the host has no free peer slot";
        return kInvalidPeer;
    }
    // Both ends are made together: ids first, so each link names the other's
    const PeerId ours = nextPeer_;
    const PeerId theirs = host->nextPeer_;
    const PeerId made = addLink(host, theirs);
    host->addLink(this, ours);
    return made;
}

void LoopbackTransport::remoteClosed(PeerId peer, uint32_t reason) {
    const auto found = links_.find(peer);
    if (found == links_.end()) return;
    found->second.remote = nullptr;
    Event event;
    event.type = EventType::Disconnected;
    event.peer = peer;
    event.reason = reason;
    inbox_.push_back(event);
}

void LoopbackTransport::disconnect(PeerId peer, uint32_t reason) {
    const auto found = links_.find(peer);
    if (found == links_.end() || found->second.remote == nullptr) return;
    // The other end gets the reason after the packets already queued for it; ours comes out of our poll
    LoopbackTransport* remote = found->second.remote;
    const PeerId remotePeer = found->second.remotePeer;
    found->second.remote = nullptr;
    remote->remoteClosed(remotePeer, reason);
    Event event;
    event.type = EventType::Disconnected;
    event.peer = peer;
    inbox_.push_back(event);
}

bool LoopbackTransport::send(PeerId peer, Channel channel, const uint8_t* data, size_t size, bool reliable) {
    const auto found = links_.find(peer);
    if (found == links_.end() || found->second.remote == nullptr) return false;
    if (static_cast<uint8_t>(channel) >= kChannelCount) return false;
    Link& link = found->second;
    link.statistics.bytesSent += size;
    ++link.statistics.packetsSent;

    LoopbackTransport* remote = link.remote;
    Event event;
    event.type = EventType::Received;
    event.peer = link.remotePeer;
    event.channel = channel;
    event.reliable = reliable;
    event.data.assign(data, data + size);
    Link& remoteLink = remote->links_[link.remotePeer];
    remoteLink.statistics.bytesReceived += size;
    ++remoteLink.statistics.packetsReceived;
    remote->inbox_.push_back(std::move(event));
    return true;
}

void LoopbackTransport::poll(std::vector<Event>& events) {
    while (!inbox_.empty()) {
        Event event = std::move(inbox_.front());
        inbox_.pop_front();
        if (event.type == EventType::Disconnected) links_.erase(event.peer);
        events.push_back(std::move(event));
    }
}

bool LoopbackTransport::peerStatistics(PeerId peer, PeerStatistics& out) const {
    const auto found = links_.find(peer);
    if (found == links_.end()) return false;
    out = found->second.statistics;
    return true;
}

void LoopbackTransport::shutdown() {
    for (auto& entry : links_) {
        Link& link = entry.second;
        if (link.remote != nullptr) link.remote->remoteClosed(link.remotePeer, 0);
    }
    links_.clear();
    inbox_.clear();
    if (listeningPort_ != 0) network_.listeners_.erase(listeningPort_);
    listeningPort_ = 0;
}

}  // namespace Host::Network
