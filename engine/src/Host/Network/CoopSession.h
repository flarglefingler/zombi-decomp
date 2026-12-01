#pragma once

// CoopSession: the host's implementation of the gamecode's session interface (Abi/Coop.h, coop::Session) over a
// Network::Session (docs/after-finishing/coop.md 2 and 5.4). It owns the transport stack (ENet, with the simulated
// link of Network/SimulatedLink.h when a test asks for one), reads it once a frame (update), queues the game's
// bytes for the gamecode's poll() and keeps notices for the host's log (who joined, a refusal, the host quitting).
// The clock is its own: update() takes the frame's length, so a headless run and a window count the same time.
//
// Ours: the original has no network code of its own to mirror (coop.md 3.4).

#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "Abi/Coop.h"
#include "Network/Session.h"
#include "Network/SimulatedLink.h"

namespace Host::Network {

struct CoopOptions {
    bool host = false;
    uint16_t port = 0;        // the host's UDP port (0 picks one), a guest's target
    std::string address;      // a guest's host: a dotted address or a name
    std::string playerName = "player";
    bool simulate = false;    // the simulated link between the transport and the session (tests)
    SimulatedLinkConfig simulation;
    uint64_t buildId = 0;
    uint8_t fingerprintByte = 0;  // [I] the data fingerprint of a headless run (step C4 supplies the real one)
};

class CoopSession final : public coop::Session {
public:
    // Becomes the host or starts the join; null with `error` set when it could not listen or connect.
    static std::unique_ptr<CoopSession> start(const CoopOptions& options, std::string* error);

    // Once a frame, at its start: the frame's length advances the session's clock (and the simulated link's tick),
    // the transport is read and what arrived is sorted into the gamecode's queue and the notices.
    void update(double frameMilliseconds);

    // Pushes what was sent this frame onto the wire (the frame's end).
    void flush() { session_->flush(); }

    // True once a guest is accepted (a host: someone is in; nothing to wait for before that).
    bool joined() const { return state() == SessionState::Joined; }
    SessionState state() const { return session_->state(); }
    uint16_t listeningPort() { return session_->transport().listeningPort(); }
    bool refused() const { return refused_; }
    const std::vector<std::string>& notices() const { return notices_; }
    void clearNotices() { notices_.clear(); }

    // coop::Session
    bool active() const override;
    bool isHost() const override { return session_->isHost(); }
    uint8_t localPlayerId() const override { return session_->localPlayerId(); }
    int peerCount() const override;
    bool peer(int index, coop::Peer& out) const override;
    bool send(uint8_t playerId, coop::Channel channel, const uint8_t* data, size_t size, bool reliable) override;
    bool sendToAll(coop::Channel channel, const uint8_t* data, size_t size, bool reliable) override;
    bool poll(coop::Message& out) override;
    uint64_t timeMilliseconds() const override { return uint64_t(clockMilliseconds_); }

private:
    CoopSession() = default;
    std::vector<PlayerInfo> others() const;

    // (`Session` alone would be the base class's name)
    std::unique_ptr<Network::Session> session_;
    SimulatedLink* link_ = nullptr;
    double clockMilliseconds_ = 0.0;
    double frameMilliseconds_ = 1000.0 / 60.0;
    uint64_t frames_ = 0;
    bool refused_ = false;
    std::deque<coop::Message> inbox_;
    std::vector<std::string> notices_;
};

}  // namespace Host::Network
