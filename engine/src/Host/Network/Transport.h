#pragma once

// Transport: the co-op line's byte pipe between machines (docs/after-finishing/coop.md 5.4). A transport knows
// peers, channels and packets and nothing about the game or the session's rules; the session (Session.h) is built
// on top of one. The backends are the ENet one (EnetTransport.h), the in-memory one for tests (LoopbackTransport.h)
// and a wrapper that makes any of them lossy and slow in a repeatable way (SimulatedLink.h).
//
// Ours: the original has no network code of its own to mirror (coop.md 3.4). A transport is driven from one thread:
// the caller calls poll() once a frame and gets everything that happened since the last call.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Host::Network {

// A connected remote machine, as the transport numbers it (never reused within one transport's life).
using PeerId = uint32_t;
constexpr PeerId kInvalidPeer = 0;

// The three channels (coop.md 5.2). Each is its own ordering stream. The numbers are on the wire.
enum class Channel : uint8_t {
    Control = 0,  // reliable, ordered: the session's handshake and notices
    Events = 1,   // reliable, ordered: doors, items, damage, objectives
    State = 2,    // unreliable: positions and animation states, 20 a second; a lost packet is replaced by the next
};
constexpr uint8_t kChannelCount = 3;

struct Address {
    std::string host;  // a dotted IPv4 address or a name (a Tailscale name, a LAN host)
    uint16_t port = 0;
};

// What a transport can say about one peer. Round trip and loss are the backend's own estimates (ENet's smoothed
// values); the byte and packet counts are of the packets this transport sent and received for the peer, headers
// of the backend not included.
struct PeerStatistics {
    uint32_t roundTripMilliseconds = 0;
    uint32_t roundTripVarianceMilliseconds = 0;
    float lossFraction = 0.0f;  // 0 to 1, of the packets the backend sent
    uint64_t bytesSent = 0;
    uint64_t bytesReceived = 0;
    uint64_t packetsSent = 0;
    uint64_t packetsReceived = 0;
};

enum class EventType : uint8_t {
    Connected,     // a peer is up (one we connected to, or one that connected to us)
    Disconnected,  // a peer is gone: it left, it was disconnected by us, or it timed out; `reason` is its code
    Received,      // a packet from the peer, on `channel`
};

struct Event {
    EventType type = EventType::Received;
    PeerId peer = kInvalidPeer;
    Channel channel = Channel::Control;
    bool reliable = false;  // Received: the packet was sent reliable
    uint32_t reason = 0;    // Disconnected: the code the peer gave (0 for a lost connection)
    std::vector<uint8_t> data;
};

class Transport {
public:
    virtual ~Transport() = default;

    // Starts accepting connections on a UDP port (0 picks a free one; listeningPort() says which). `maxPeers` is
    // the number of connections held at once. False with the reason in `error`.
    virtual bool listen(uint16_t port, uint32_t maxPeers, std::string* error) = 0;
    virtual uint16_t listeningPort() const = 0;

    // Starts a connection; the peer is up when a Connected event for the returned id comes out of poll(). A
    // refused or unreachable address ends as a Disconnected event for the same id. kInvalidPeer on a bad address.
    virtual PeerId connect(const Address& address, std::string* error) = 0;

    // Closes a connection after everything sent before it has been sent. The peer gets `reason`; a
    // Disconnected event for the peer comes out of poll() here too.
    virtual void disconnect(PeerId peer, uint32_t reason) = 0;

    // Queues a packet. Reliable packets arrive, in order within their channel; unreliable ones may not. False
    // when the peer is unknown or the packet is too large.
    virtual bool send(PeerId peer, Channel channel, const uint8_t* data, size_t size, bool reliable) = 0;

    // Everything that happened since the last call, appended to `events` in order. Never blocks.
    virtual void poll(std::vector<Event>& events) = 0;

    // Pushes what is queued onto the wire now (otherwise the next poll does).
    virtual void flush() = 0;

    virtual bool peerStatistics(PeerId peer, PeerStatistics& out) const = 0;

    // Disconnects every peer, closes the sockets and forgets the peers. The object can listen or connect again.
    virtual void shutdown() = 0;

    virtual const char* name() const = 0;
};

}  // namespace Host::Network
