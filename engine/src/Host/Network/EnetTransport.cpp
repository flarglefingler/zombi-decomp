#include "Network/EnetTransport.h"
#include "Network/Discovery.h"
#include "Network/Message.h"

#include <enet/enet.h>

#include <algorithm>
#include <chrono>
#include <mutex>
#include <thread>
#include <unordered_map>

namespace Host::Network {

namespace {

// ENet's library start-up is counted, so transports can come and go
std::mutex g_enetMutex;
int g_enetUsers = 0;

bool enetAcquire() {
    std::lock_guard<std::mutex> lock(g_enetMutex);
    if (g_enetUsers == 0 && enet_initialize() != 0) return false;
    ++g_enetUsers;
    return true;
}

void enetRelease() {
    std::lock_guard<std::mutex> lock(g_enetMutex);
    if (--g_enetUsers == 0) enet_deinitialize();
}

// A connection is held at most this many peers wide, whatever a caller asks (ENet's own limit is 4095)
constexpr uint32_t kMaxPeers = 32;
// What one poll takes out of ENet at most, so a flood cannot starve a frame
constexpr int kMaxEventsPerPoll = 4096;
// How long shutdown() lets the disconnects reach their peers
constexpr int kShutdownMilliseconds = 100;

}  // namespace

struct EnetTransport::State {
    struct PeerRecord {
        ENetPeer* peer = nullptr;
        uint64_t bytesSent = 0;
        uint64_t bytesReceived = 0;
        uint64_t packetsSent = 0;
        uint64_t packetsReceived = 0;
        bool disconnecting = false;  // disconnect() asked, with `reason`
        uint32_t reason = 0;
    };

    bool acquired = false;
    ENetHost* host = nullptr;
    uint16_t port = 0;
    PeerId nextPeer = 1;
    std::unordered_map<PeerId, PeerRecord> peers;

    // ENet keeps a peer's id in its user-data pointer
    static PeerId peerIdOf(const ENetPeer* peer) {
        return static_cast<PeerId>(reinterpret_cast<uintptr_t>(peer->data));
    }

    bool ensureHost(const ENetAddress* address, uint32_t maxPeers, std::string* error) {
        if (host != nullptr) return true;
        if (!acquired) {
            if (!enetAcquire()) {
                if (error) *error = "enet_initialize failed";
                return false;
            }
            acquired = true;
        }
        host = enet_host_create(address, maxPeers < kMaxPeers ? maxPeers : kMaxPeers, kChannelCount, 0, 0);
        if (host == nullptr) {
            if (error) *error = "enet_host_create failed (the port may be in use)";
            return false;
        }
        return true;
    }
};

EnetTransport::EnetTransport() : state_(new State) {}

EnetTransport::~EnetTransport() { shutdown(); }

bool EnetTransport::listen(uint16_t port, uint32_t maxPeers, std::string* error) {
    if (state_->host != nullptr) {
        if (error) *error = "the transport already has a host";
        return false;
    }
    ENetAddress address;
    address.host = ENET_HOST_ANY;
    address.port = port;
    if (!state_->ensureHost(&address, maxPeers, error)) return false;
    state_->port = state_->host->address.port;
    return true;
}

uint16_t EnetTransport::listeningPort() const { return state_->port; }

PeerId EnetTransport::connect(const Address& address, std::string* error) {
    // Initialize Winsock before resolving the address, even on a guest-only launch.
    if (!state_->ensureHost(nullptr, kMaxPeers, error)) return kInvalidPeer;
    ENetAddress target;
    if (enet_address_set_host(&target, address.host.c_str()) != 0) {
        if (error) *error = "cannot resolve '" + address.host + "'";
        return kInvalidPeer;
    }
    target.port = address.port;
    ENetPeer* peer = enet_host_connect(state_->host, &target, kChannelCount, 0);
    if (peer == nullptr) {
        if (error) *error = "no free peer slot";
        return kInvalidPeer;
    }
    const PeerId id = state_->nextPeer++;
    peer->data = reinterpret_cast<void*>(static_cast<uintptr_t>(id));
    state_->peers[id].peer = peer;
    return id;
}

void EnetTransport::disconnect(PeerId peer, uint32_t reason) {
    const auto found = state_->peers.find(peer);
    if (found == state_->peers.end()) return;
    // after everything already queued has gone out
    enet_peer_disconnect_later(found->second.peer, reason);
    found->second.disconnecting = true;
    found->second.reason = reason;
}

bool EnetTransport::send(PeerId peer, Channel channel, const uint8_t* data, size_t size, bool reliable) {
    const auto found = state_->peers.find(peer);
    if (found == state_->peers.end() || static_cast<uint8_t>(channel) >= kChannelCount) return false;
    ENetPacket* packet = enet_packet_create(data, size, reliable ? ENET_PACKET_FLAG_RELIABLE : 0);
    if (packet == nullptr) return false;
    if (enet_peer_send(found->second.peer, static_cast<enet_uint8>(channel), packet) != 0) {
        enet_packet_destroy(packet);
        return false;
    }
    found->second.bytesSent += size;
    ++found->second.packetsSent;
    return true;
}

void EnetTransport::poll(std::vector<Event>& events) {
    if (state_->host == nullptr) return;
    ENetEvent received;
    for (int count = 0; count < kMaxEventsPerPoll; ++count) {
        if (enet_host_service(state_->host, &received, 0) <= 0) break;
        if (received.type == ENET_EVENT_TYPE_CONNECT) {
            PeerId id = State::peerIdOf(received.peer);
            if (id == kInvalidPeer) {
                // a peer that connected to us
                id = state_->nextPeer++;
                received.peer->data = reinterpret_cast<void*>(static_cast<uintptr_t>(id));
                state_->peers[id].peer = received.peer;
            }
            // ENet's congestion control drops unreliable packets when the round trip it measures rises, and over
            // a frame loop's 10 to 50 ms polling it rises on loopback; the state updates are small and a lost one
            // costs nothing, but a throttled one is a lost one that nothing explains: deceleration 0 keeps it off
            enet_peer_throttle_configure(received.peer, ENET_PEER_PACKET_THROTTLE_INTERVAL,
                                         ENET_PEER_PACKET_THROTTLE_ACCELERATION, 0);
            // A machine that loads a level does not answer for the seconds it takes (a rebirth or an airlock's load): the
            // peer is given 20 s of silence (60 at most) before it is dropped, ENet's default is 5
            enet_peer_timeout(received.peer, 0, 20000, 60000);
            Event event;
            event.type = EventType::Connected;
            event.peer = id;
            events.push_back(std::move(event));
        } else if (received.type == ENET_EVENT_TYPE_DISCONNECT) {
            const PeerId id = State::peerIdOf(received.peer);
            if (id == kInvalidPeer) continue;
            Event event;
            event.type = EventType::Disconnected;
            event.peer = id;
            event.reason = received.data;
            events.push_back(std::move(event));
            received.peer->data = nullptr;
            state_->peers.erase(id);
        } else if (received.type == ENET_EVENT_TYPE_RECEIVE) {
            const PeerId id = State::peerIdOf(received.peer);
            const auto found = state_->peers.find(id);
            if (found != state_->peers.end() && received.channelID < kChannelCount) {
                Event event;
                event.type = EventType::Received;
                event.peer = id;
                event.channel = static_cast<Channel>(received.channelID);
                event.reliable = (received.packet->flags & ENET_PACKET_FLAG_RELIABLE) != 0;
                event.data.assign(received.packet->data, received.packet->data + received.packet->dataLength);
                found->second.bytesReceived += received.packet->dataLength;
                ++found->second.packetsReceived;
                events.push_back(std::move(event));
            }
            enet_packet_destroy(received.packet);
        }
    }
}

void EnetTransport::flush() {
    if (state_->host != nullptr) enet_host_flush(state_->host);
}

bool EnetTransport::peerStatistics(PeerId peer, PeerStatistics& out) const {
    const auto found = state_->peers.find(peer);
    if (found == state_->peers.end()) return false;
    const State::PeerRecord& record = found->second;
    out.roundTripMilliseconds = record.peer->roundTripTime;
    out.roundTripVarianceMilliseconds = record.peer->roundTripTimeVariance;
    out.lossFraction = static_cast<float>(record.peer->packetLoss) / static_cast<float>(ENET_PEER_PACKET_LOSS_SCALE);
    out.bytesSent = record.bytesSent;
    out.bytesReceived = record.bytesReceived;
    out.packetsSent = record.packetsSent;
    out.packetsReceived = record.packetsReceived;
    return true;
}

void EnetTransport::shutdown() {
    if (state_->host != nullptr) {
        // (a peer already told why keeps its reason: the host's quit reaches its guests as one)
        for (auto& entry : state_->peers)
            enet_peer_disconnect(entry.second.peer, entry.second.disconnecting ? entry.second.reason : 0);
        // let the disconnects go out and be answered, discarding what comes back
        ENetEvent discarded;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(kShutdownMilliseconds);
        while (!state_->peers.empty() && std::chrono::steady_clock::now() < deadline) {
            if (enet_host_service(state_->host, &discarded, 10) <= 0) continue;
            if (discarded.type == ENET_EVENT_TYPE_RECEIVE) enet_packet_destroy(discarded.packet);
            if (discarded.type == ENET_EVENT_TYPE_DISCONNECT) state_->peers.erase(State::peerIdOf(discarded.peer));
        }
        enet_host_destroy(state_->host);
        state_->host = nullptr;
    }
    state_->peers.clear();
    state_->port = 0;
    if (state_->acquired) {
        enetRelease();
        state_->acquired = false;
    }
}

// LAN announcements use a separate, nonblocking socket. Direct joins never
// depend on a broadcast making it through the router or local firewall.
namespace {

constexpr uint16_t kLanPort = 27961;
constexpr uint8_t kLanRecord = 1;
constexpr uint32_t kLanMagic = 0x5A434F50;  // ZCOP
constexpr size_t kLanLimit = 8;  // the lobby menu's visible rows
using Clock = std::chrono::steady_clock;

class LanDiscovery final : public Discovery {
public:
    ~LanDiscovery() override { closeSocket(); }
    const char* name() const override { return "UDP LAN"; }

    bool announce(const ServiceInfo& service, std::string* error) override {
        MessageWriter record(kLanRecord);
        record.u32(kLanMagic).u16(service.port).string(service.name);
        for (const char* key : {"version", "players", "playing"}) {
            const auto field = service.text.find(key);
            if (field == service.text.end()) return false;
            record.string(field->second);
        }
        if (!record.ok() || !service.port) return false;
        if (announcement_.empty() && !openSocket(false, error)) return false;
        announcement_ = record.finish();
        next_ = {};
        return true;
    }

    void withdraw() override {
        if (!announcement_.empty()) closeSocket();
    }

    bool browse(std::string* error) override { return openSocket(true, error); }
    void stopBrowsing() override {
        if (announcement_.empty()) closeSocket();
    }

    void poll(std::vector<DiscoveryEvent>& events) override {
        if (socket_ == ENET_SOCKET_NULL) return;
        const auto now = Clock::now();
        if (!announcement_.empty()) {
            if (now < next_) return;
            next_ = now + std::chrono::seconds(1);
            const ENetAddress target{ENET_HOST_BROADCAST, kLanPort};
            ENetBuffer buffer;
            buffer.data = announcement_.data();
            buffer.dataLength = announcement_.size();
            enet_socket_send(socket_, &target, &buffer, 1);
            return;
        }

        for (auto it = seen_.begin(); it != seen_.end();) {
            if (now - it->second.last < std::chrono::seconds(4)) {
                ++it;
                continue;
            }
            events.push_back({DiscoveryEventType::Lost, it->second.info});
            it = seen_.erase(it);
        }
        // Bound both work per frame and the set of remembered senders.
        for (int i = 0; i < 16; ++i) {
            uint8_t packet[256];
            ENetBuffer buffer;
            buffer.data = packet;
            buffer.dataLength = sizeof packet;
            ENetAddress from{};
            const int size = enet_socket_receive(socket_, &from, &buffer, 1);
            if (size <= 0) break;
            MessageReader record(packet, size_t(size));
            if (record.type() != kLanRecord || record.u32() != kLanMagic) continue;
            ServiceInfo info;
            info.port = record.u16();
            info.name = record.string(40);
            info.text["version"] = record.string(22);
            info.text["players"] = record.string(1);
            info.text["playing"] = record.string(1);
            if (!record.atEnd() || !info.port || info.name.empty() ||
                std::any_of(info.name.begin(), info.name.end(), [](unsigned char c) { return c < 32 || c == 127; }) ||
                info.text["players"] < "1" || info.text["players"] > "4" ||
                (info.text["playing"] != "0" && info.text["playing"] != "1"))
                continue;
            char ip[16];
            if (enet_address_get_host_ip(&from, ip, sizeof ip) != 0) continue;
            info.address = ip;
            auto key = std::make_pair(from.host, info.port);
            if (seen_.size() >= kLanLimit && !seen_.count(key)) continue;
            auto& entry = seen_[key];
            entry.last = now;
            if (entry.info.name == info.name && entry.info.text == info.text) continue;
            entry.info = info;
            events.push_back({DiscoveryEventType::Found, info});
        }
    }

private:
    bool openSocket(bool listen, std::string* error) {
        closeSocket();
        if (enetAcquire()) {
            socket_ = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
            if (socket_ != ENET_SOCKET_NULL) {
                const ENetAddress local{ENET_HOST_ANY, kLanPort};
                if (enet_socket_set_option(socket_, ENET_SOCKOPT_NONBLOCK, 1) == 0 &&
                    enet_socket_set_option(socket_, listen ? ENET_SOCKOPT_REUSEADDR : ENET_SOCKOPT_BROADCAST, 1) == 0 &&
                    (!listen || enet_socket_bind(socket_, &local) == 0))
                    return true;
                enet_socket_destroy(socket_);
                socket_ = ENET_SOCKET_NULL;
            }
            enetRelease();
        }
        if (error) *error = "Could not open the LAN socket.";
        return false;
    }

    void closeSocket() {
        if (socket_ == ENET_SOCKET_NULL) return;
        enet_socket_destroy(socket_);
        socket_ = ENET_SOCKET_NULL;
        enetRelease();
        announcement_.clear();
        seen_.clear();
    }

    struct Entry {
        Clock::time_point last;
        ServiceInfo info;
    };
    ENetSocket socket_ = ENET_SOCKET_NULL;
    Clock::time_point next_{};
    std::vector<uint8_t> announcement_;
    std::map<std::pair<uint32_t, uint16_t>, Entry> seen_;
};

}  // namespace

std::unique_ptr<Discovery> makeLanDiscovery() { return std::make_unique<LanDiscovery>(); }

}  // namespace Host::Network
