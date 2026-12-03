#pragma once

// Session: a co-op session over a Transport (docs/after-finishing/coop.md 5.4). One machine hosts and up to three
// join, so a session has up to four players: the host is player 0 and each guest gets the lowest free id from 1.
// It knows how to join and be joined, who is in, and how a session ends; what the players say to each other is
// the game's own bytes (an Application message), which it carries and does not read. Guests talk to the host
// only; the host can send to anyone and relays whatever it chooses.
//
// The handshake (everything on the control channel, reliable):
//   guest   Hello         protocol version first, then build id, data fingerprint (32 bytes the caller supplies:
//                         the game's data, see Abi/Coop.h), the player's name and the run's token (a guest that comes
//                         back with the token of a player still in replaces it: its old link is dead)
//   host    Welcome       the guest's id and the players, or Refuse with a reason code and a text:
//                         ProtocolVersion, DataFingerprint, BuildMismatch (when the host requires the same
//                         build), SessionFull
//   host    PlayerJoined  to the guests already in; PlayerLeft when one goes; HostQuit when the host ends it
//   guest   Leave         the polite way out
//   both    Ping          once a second, unreliable; with a silence limit set, a player not heard from for that long is
//                         gone (the host drops the guest, a guest leaves): the lobby's, where no level load stalls a
//                         machine (the link's own timeout waits 20 to 60 s for those)
// The version is the first field of Hello and of nothing that changes, so a host that does not know a guest's
// protocol can still say so. A packet that does not read (short, a tail, a name with control characters, a type
// at the wrong time) is a protocol violation: the peer is disconnected and nothing it said is used.
//
// Time is the caller's: update(nowMilliseconds) is called once a frame with a clock the caller owns (a frame
// count times the frame length in a test), and the timeouts count in it.
//
// Ours: the original has no network code of its own to mirror.

#include <array>
#include <memory>
#include <string>
#include <vector>

#include "Network/Message.h"
#include "Network/Transport.h"

namespace Host::Network {

constexpr int kMaxPlayers = 4;
constexpr uint8_t kHostPlayerId = 0;
constexpr uint8_t kNoPlayer = 0xFF;
constexpr uint16_t kProtocolVersion = 2;  // 2: Hello's token, Ping
constexpr size_t kFingerprintSize = 32;
constexpr size_t kMaxPlayerNameLength = 31;
constexpr uint64_t kHandshakeTimeoutMilliseconds = 5000;  // a connected peer must have said Hello by then
constexpr uint64_t kJoinTimeoutMilliseconds = 10000;      // a join must have been answered by then
constexpr uint64_t kPingPeriodMilliseconds = 1000;        // a Ping to each other player this often

using Fingerprint = std::array<uint8_t, kFingerprintSize>;

// Why a join was refused or a player left. The numbers are on the wire.
enum class ReasonCode : uint8_t {
    None = 0,
    ProtocolVersion = 1,
    DataFingerprint = 2,
    BuildMismatch = 3,
    SessionFull = 4,
    Malformed = 5,
    Timeout = 6,
    HostQuit = 7,
    Left = 8,
    ConnectionLost = 9,
};
const char* reasonName(ReasonCode reason);
std::string reasonText(ReasonCode reason);

// A name is up to kMaxPlayerNameLength bytes with no control characters (UTF-8 above ASCII is fine).
bool playerNameIsValid(const std::string& name);

struct SessionIdentity {
    uint16_t protocolVersion = kProtocolVersion;
    uint64_t buildId = 0;
    Fingerprint dataFingerprint{};
    std::string playerName;
    // This run's token in Hello (0: the process's own, made once at random; a rejoin from the same run carries the same)
    uint64_t token = 0;
    // host only
    bool requireSameBuild = true;
    int maxPlayers = kMaxPlayers;
};

struct PlayerInfo {
    uint8_t id = kNoPlayer;
    std::string name;
};

enum class SessionState : uint8_t {
    Idle,     // nothing started
    Hosting,  // listening
    Joining,  // a guest, connecting or waiting for the host's answer
    Joined,   // a guest, in
    Ended,    // over: left, refused, the host quit or the connection was lost
};

enum class SessionEventType : uint8_t {
    JoinAccepted,    // guest: you are in as `playerId`; `players` is everyone
    JoinRefused,     // guest: `reason` and the host's `text`
    PlayerJoined,    // `playerId` and its name in `text`
    PlayerLeft,      // `playerId`, `reason` and the name in `text`
    HostQuit,        // guest: the host ended the session
    ConnectionLost,  // guest: the host is gone without a word
    Received,        // the game's bytes from `playerId`, on `channel`
};

struct SessionEvent {
    SessionEventType type = SessionEventType::Received;
    uint8_t playerId = kNoPlayer;
    ReasonCode reason = ReasonCode::None;
    std::string text;
    Channel channel = Channel::Control;
    std::vector<uint8_t> data;
    std::vector<PlayerInfo> players;
};

class Session {
public:
    Session(std::unique_ptr<Transport> transport, const SessionIdentity& identity);
    ~Session();
    Session(const Session&) = delete;
    Session& operator=(const Session&) = delete;

    // Becomes the host, listening on a UDP port (0 picks one: transport().listeningPort()).
    bool host(uint16_t port, std::string* error);
    // Becomes a guest of the host at `address`; the answer comes as a JoinAccepted or JoinRefused event.
    bool join(const Address& address, std::string* error);
    // A guest says Leave, the host sends HostQuit to everyone; the session is Ended. No events come from it.
    void leave();

    // Pushes what is queued onto the wire now (update() does it at its end).
    void flush();

    // A player not heard from (a Ping or anything else) for `milliseconds` is gone: the host drops the guest
    // (ConnectionLost), a guest ends the session (ConnectionLost). 0: off, the transport's own timeout only.
    void silenceLimitSet(uint64_t milliseconds);

    // Reads the transport and acts on it, appending what the caller should know to `events`.
    void update(uint64_t nowMilliseconds, std::vector<SessionEvent>& events);

    // The game's bytes to one player (a guest can name only the host) or to everyone (a guest's "everyone" is
    // the host). False when the player is not in, the session is not running or the bytes are too large.
    bool send(uint8_t playerId, Channel channel, const uint8_t* data, size_t size, bool reliable);
    bool sendToAll(Channel channel, const uint8_t* data, size_t size, bool reliable);

    SessionState state() const { return state_; }
    bool isHost() const { return state_ == SessionState::Hosting; }
    // The id this machine plays as: 0 for the host, the assigned one for a joined guest, kNoPlayer otherwise.
    uint8_t localPlayerId() const;
    // Everyone in, host first. A guest has the list once it is Joined.
    std::vector<PlayerInfo> players() const;
    bool playerStatistics(uint8_t playerId, PeerStatistics& out) const;
    uint64_t currentTimeMilliseconds() const { return nowMilliseconds_; }
    const SessionIdentity& identity() const { return identity_; }
    Transport& transport() { return *transport_; }

private:
    // One peer the host has, from its connecting to its leaving
    struct Remote {
        PeerId peer = kInvalidPeer;
        uint8_t playerId = kNoPlayer;
        std::string name;
        bool greeted = false;
        uint64_t connectedAtMilliseconds = 0;
        uint64_t heardMilliseconds = 0;  // the last thing it said
        uint64_t token = 0;              // its Hello's
    };

    // Session.cpp: the guest's side and the shared helpers
    void restart();
    void guestHandle(const Event& event, std::vector<SessionEvent>& out);
    void guestReceive(const Event& event, std::vector<SessionEvent>& out);
    void guestEnd(SessionEventType type, ReasonCode reason, const std::string& text, std::vector<SessionEvent>& out);
    bool sendMessage(PeerId peer, Channel channel, const std::vector<uint8_t>& packet, bool reliable);
    std::vector<uint8_t> applicationPacket(uint8_t from, const uint8_t* data, size_t size) const;

    // SessionHost.cpp: the host's side
    void hostHandle(const Event& event, std::vector<SessionEvent>& out);
    void hostReceive(const Event& event, std::vector<SessionEvent>& out);
    void hostHello(Remote& remote, MessageReader& reader, std::vector<SessionEvent>& out);
    void hostWelcome(Remote& remote, const std::string& name, uint64_t token, std::vector<SessionEvent>& out);
    void hostRefuse(Remote& remote, ReasonCode reason, const std::string& text);
    void hostViolation(Remote& remote, std::vector<SessionEvent>& out);
    void hostRemove(Remote& remote, ReasonCode reason, bool closeConnection, std::vector<SessionEvent>& out);
    void hostCheckTimeouts(std::vector<SessionEvent>& out);
    void pingAndListen(std::vector<SessionEvent>& out);
    Remote* findRemote(PeerId peer);
    Remote* findGuest(uint8_t playerId);
    int greetedCount() const;
    uint8_t freePlayerId() const;

    std::unique_ptr<Transport> transport_;
    SessionIdentity identity_;
    SessionState state_ = SessionState::Idle;
    uint64_t nowMilliseconds_ = 0;
    std::vector<Event> pending_;
    uint64_t silenceLimitMilliseconds_ = 0;
    uint64_t pingedMilliseconds_ = 0;

    // host
    std::vector<Remote> remotes_;
    // guest
    PeerId hostPeer_ = kInvalidPeer;
    uint8_t localId_ = kNoPlayer;
    std::vector<PlayerInfo> guestPlayers_;
    uint64_t joinStartedMilliseconds_ = 0;
    uint64_t hostHeardMilliseconds_ = 0;
    bool joinClockStarted_ = false;
};

}  // namespace Host::Network
