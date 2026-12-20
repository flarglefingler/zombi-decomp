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

// The first byte of the lobby's messages (0xF0 is the join package's, 0xF1 the world's)
constexpr uint8_t kLobbyFirstKind = 0xFA;

struct CoopOptions {
    bool host = false;
    uint16_t port = 0;        // the host's UDP port (0 picks one), a guest's target
    std::string address;      // a guest's host: a dotted address or a name
    std::string playerName = "player";
    bool simulate = false;    // the simulated link between the transport and the session (tests)
    SimulatedLinkConfig simulation;
    uint64_t buildId = 0;
    uint64_t reconnectToken = 0;  // the menu guest's last connection to this endpoint
    // The session's clock follows the wall clock, not the frames' lengths added up: a window, or a paced run. A frame that
    // takes longer than its length (a loaded machine) would otherwise slow the clock the others' states are shown by
    bool wallClock = false;
    uint8_t fingerprintByte = 0;  // [I] the data fingerprint of a headless run (the real one is a later step's)

    // The host's join package (docs/after-finishing/coop.md 5.3): the bytes a guest gets as it is let in, the host's
    // save as it stands on disk ("joining happens at a save"); empty sends nothing
    std::vector<uint8_t> package;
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

    // The host layer's own world messages (a first byte of 0xF1 and up; 0xF0 is the package): what Host/Tools/Play's co-op
    // world sends and reads, never the gamecode's
    bool layerPoll(coop::Message& out);

    // The lobby's own messages (a first byte of kLobbyFirstKind and up: Host/Tools/Play/CoopLobby's START), apart from the
    // world's so the menu reads them before any level is loaded
    bool lobbyPoll(coop::Message& out) {
        if (lobbyInbox_.empty()) return false;
        out = std::move(lobbyInbox_.front());
        lobbyInbox_.pop_front();
        return true;
    }

    // A guest: the host's package, once all of it has come (the host's own messages, never the gamecode's)
    void deferJoins() { deferJoins_ = true; }
    uint32_t pendingJoins() const { return pendingJoins_; }
    void packageSend(uint8_t playerId, const std::vector<uint8_t>& package);
    bool packageReady() const { return packageReady_; }
    const std::vector<uint8_t>& package() const { return package_; }

    // The session's silence limit (Session::silenceLimitSet): the lobby's while it waits for START, off once the game loads
    void silenceLimitSet(uint64_t milliseconds) { session_->silenceLimitSet(milliseconds); }

    // True once a guest is accepted (a host: someone is in; nothing to wait for before that).
    bool joined() const { return state() == SessionState::Joined; }
    SessionState state() const { return session_->state(); }
    uint16_t listeningPort() { return session_->transport().listeningPort(); }
    bool refused() const { return refused_; }
    // The name this machine's player gave the session (CoopOptions::playerName; empty: none, the session's "PlayerN")
    const std::string& localName() const { return localName_; }
    const std::vector<std::string>& notices() const { return notices_; }
    void clearNotices() { notices_.clear(); }

    // coop::Session
    bool active() const override;
    bool isHost() const override { return session_->isHost(); }
    uint8_t localPlayerId() const override { return session_->localPlayerId(); }
    uint64_t rosterRevision() const { return rosterRevision_; }
    int peerCount() const override;
    bool peer(int index, coop::Peer& out) const override;
    bool send(uint8_t playerId, coop::Channel channel, const uint8_t* data, size_t size, bool reliable) override;
    bool sendToAll(coop::Channel channel, const uint8_t* data, size_t size, bool reliable) override;
    bool poll(coop::Message& out) override;
    uint64_t timeMilliseconds() const override { return uint64_t(clockMilliseconds_); }
    void nameTagsSet(const coop::NameTag* tags, int count) override { tags_.assign(tags, tags + count); }
    int nameTagCount() const override { return int(tags_.size()); }
    bool nameTag(int index, coop::NameTag& out) const override {
        if (index < 0 || size_t(index) >= tags_.size()) return false;
        out = tags_[size_t(index)];
        return true;
    }

private:
    CoopSession() = default;
    void messageReceive(SessionEvent& event);
    std::vector<SessionEvent> events_;
    uint64_t rosterRevision_ = 0;
    std::vector<PlayerInfo> peers_;  // In session order, excluding this machine. Statistics are read live.

    // (`Session` alone would be the base class's name)
    std::unique_ptr<Network::Session> session_;
    SimulatedLink* link_ = nullptr;
    bool wallClock_ = false;
    double lastWallMilliseconds_ = -1.0;
    double clockMilliseconds_ = 0.0;
    double frameMilliseconds_ = 1000.0 / 60.0;
    uint64_t frames_ = 0;
    bool refused_ = false;
    std::string localName_;
    bool deferJoins_ = false;
    uint32_t pendingJoins_ = 0;
    bool packageReceive(const std::vector<uint8_t>& data);

    std::vector<coop::NameTag> tags_;  // the frame's name tags (nameTagsSet)
    std::vector<uint8_t> package_;  // the host's to send, a guest's as it arrives
    uint32_t packageExpected_ = 0;
    bool packageReady_ = false;
    std::deque<coop::Message> inbox_;
    std::deque<coop::Message> layerInbox_;
    std::deque<coop::Message> lobbyInbox_;
    std::vector<std::string> notices_;
};

}  // namespace Host::Network
