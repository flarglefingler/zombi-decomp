#pragma once

// SimulatedLink: a Transport that wraps another and makes what it sends slow and lossy, repeatably
// (docs/after-finishing/coop.md 5.7). Fixed latency, jitter, loss and duplication; every decision comes from a
// seeded generator and every delay is counted in ticks of an explicit counter that the caller advances (a frame,
// a step of the test lockstep), never in wall time, so the same sends under the same seed come out the same.
//
// What it does to a packet, by what was asked of the transport under it:
//   unreliable   dropped with probability `loss`, delayed by latency plus or minus jitter (so packets can swap
//                places), duplicated with probability `duplication`;
//   reliable     never dropped and never reordered. A "lost" one (the same probability) is held back by the time a
//                retransmission would take (two round trips of latency and jitter), and everything behind it on
//                its channel waits too, as a reliable ordered stream does.
// A disconnect leaves after everything sent to that peer before it. Connections, the listening port and the
// statistics are the wrapped transport's. Only what this side sends is delayed: a two-way link wraps both ends.
// Four numbers are drawn from the generator for every send, whatever the settings, so the dropped packets are a
// function of the seed and of the order of sends alone.
//
// Ours: the original has no network code of its own to mirror.

#include <map>
#include <memory>

#include "Network/Transport.h"

namespace Host::Network {

struct SimulatedLinkConfig {
    double latencyMilliseconds = 0.0;  // one way
    double jitterMilliseconds = 0.0;   // each packet's delay varies by up to this much either way
    double loss = 0.0;                 // 0 to 1
    double duplication = 0.0;          // 0 to 1, unreliable packets only
    uint64_t seed = 1;
    double millisecondsPerTick = 1.0;  // the length of one tick, to turn the times above into ticks
};

// Reads "latency_ms=80,jitter_ms=10,loss=0.05,dup=0.01,seed=7,tick_ms=10" (any subset, any order). False, with
// the reason in `error`, for an unknown key, a number that does not read or a value out of range.
bool parseSimulatedLinkConfig(const std::string& text, SimulatedLinkConfig& config, std::string* error);

struct SimulatedLinkCounters {
    uint64_t sends = 0;
    uint64_t droppedUnreliable = 0;
    uint64_t duplicated = 0;
    // Control pings are also unreliable. Count state packets separately for the network test.
    uint64_t droppedStates = 0;
    uint64_t duplicatedStates = 0;
    uint64_t retransmitted = 0;  // reliable sends held back as lost
    uint64_t released = 0;       // packets handed to the wrapped transport
    uint64_t dropHash = 0;       // a running hash of the send numbers that were dropped (the repeatability proof)
};

class SimulatedLink final : public Transport {
public:
    SimulatedLink(std::unique_ptr<Transport> inner, const SimulatedLinkConfig& config);

    // The tick counter, advanced by the caller. A packet is released by the first poll() at or after its tick.
    void setTick(uint64_t tick) { tick_ = tick; }
    void advance(uint64_t ticks = 1) { tick_ += ticks; }
    uint64_t tick() const { return tick_; }

    const SimulatedLinkConfig& config() const { return config_; }
    const SimulatedLinkCounters& counters() const { return counters_; }
    size_t queuedCount() const { return queue_.size(); }
    Transport& inner() { return *inner_; }

    bool listen(uint16_t port, uint32_t maxPeers, std::string* error) override;
    uint16_t listeningPort() const override { return inner_->listeningPort(); }
    PeerId connect(const Address& address, std::string* error) override;
    void disconnect(PeerId peer, uint32_t reason) override;
    bool send(PeerId peer, Channel channel, const uint8_t* data, size_t size, bool reliable) override;
    void poll(std::vector<Event>& events) override;
    void flush() override;
    bool peerStatistics(PeerId peer, PeerStatistics& out) const override { return inner_->peerStatistics(peer, out); }
    void shutdown() override;
    const char* name() const override { return "simulated"; }

private:
    struct Pending {
        PeerId peer = kInvalidPeer;
        Channel channel = Channel::Control;
        bool reliable = false;
        bool isDisconnect = false;
        uint32_t reason = 0;
        std::vector<uint8_t> data;
    };
    // released in order of (tick, the order they were queued in)
    using Key = std::pair<uint64_t, uint64_t>;

    uint64_t ticksFor(double milliseconds) const;
    double nextUniform();
    void enqueue(uint64_t dueTick, Pending&& pending);
    void release();

    std::unique_ptr<Transport> inner_;
    SimulatedLinkConfig config_;
    SimulatedLinkCounters counters_;
    uint64_t generatorState_;
    uint64_t tick_ = 0;
    uint64_t order_ = 0;
    std::map<Key, Pending> queue_;
    // the last due tick of the reliable packets on a channel, and of anything at all to a peer
    std::map<std::pair<PeerId, uint8_t>, uint64_t> lastReliableDue_;
    std::map<PeerId, uint64_t> lastDueForPeer_;
};

}  // namespace Host::Network
