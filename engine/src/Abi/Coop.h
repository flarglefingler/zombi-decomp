#pragma once

// Coop: the gamecode's boundary to a co-op session (docs/after-finishing/coop.md 2 and 5.4). The gamecode reaches
// the engine and the host only through `Abi/`, so a session is an interface here and the host implements it over
// `Host/Network` (its Session, an ENet transport underneath). Nothing in this header knows how bytes travel.
//
// The shape: is a session on (`active`), am I the host, which player am I (the session's own player id: the host
// is 0 and each guest takes the lowest free number up to 3), who else is in, and bytes in and out on three
// channels. What a byte means is the gamecode's; the session only carries it. Time is the session's own clock, in
// milliseconds, so the gamecode never reads a wall clock for a network decision.
//
// Header-only. The gamecode gets it from the interface registry under `kSessionInterface` (Rabbids/Library/Library.cpp
// keeps it in `g_coop_Session`; a run with no session has none and the gamecode uses `NoSession`).
//
// Ours (names.csv, source `invented`): the original's own network hook is the DLL's `gamenet::Interface`, whose
// exe side is a null object (coop.md 3.4); this is the interface the host puts behind it.

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace coop {

// The name the host registers the session under in the interface registry (Abi/Library.h); the gamecode keeps
// `NoSession` when the registry has none
constexpr const char* kSessionInterface = "coop::Session";

// The save slot a guest's copy of the host's campaign goes in: not one of the front end's (SaveManager::kSlotCount is
// 2), so the guest's own campaign is never touched (docs/after-finishing/coop.md 5.3)
constexpr uint32_t kGuestSaveSlot = 2;

constexpr int kMaxPlayers = 4;
constexpr uint8_t kHostPlayerId = 0;
constexpr uint8_t kNoPlayer = 0xFF;

// The three channels (the same numbers as the host's Host::Network::Channel).
enum class Channel : uint8_t {
    Control = 0,  // reliable, ordered: the session's own notices
    Events = 1,   // reliable, ordered: doors, items, damage, objectives
    State = 2,    // unreliable: positions and animation states, about 20 a second
};

// Another player in the session.
struct Peer {
    uint8_t playerId = kNoPlayer;
    std::string name;
    bool isHost = false;
    uint32_t roundTripMilliseconds = 0;
    float lossFraction = 0.0f;  // 0 to 1
};

// A packet from another player.
struct Message {
    uint8_t from = kNoPlayer;
    Channel channel = Channel::Events;
    std::vector<uint8_t> data;
};

// A name over another player's head (ours: the gamecode names where, the host's window draws it): a point in the world, and the text
struct NameTag {
    float position[3] = {};
    char text[24] = {};
    float alpha = 1.0f;  // 0 to 1: its fade (in and out as the game's gamer tag does, and with distance)
};

class Session {
public:
    virtual ~Session() = default;

    // The tags of the frame, set by the gamecode (CoopLink) and read by the window's overlay when it draws; none in a single-player run.
    virtual void nameTagsSet(const NameTag*, int) {}
    virtual int nameTagCount() const { return 0; }
    virtual bool nameTag(int, NameTag&) const { return false; }

    // A session is running: this machine is the host or a guest that is in. False in a single-player run.
    virtual bool active() const = 0;
    virtual bool isHost() const = 0;
    // This machine's player id in the session, kNoPlayer when there is no session.
    virtual uint8_t localPlayerId() const = 0;

    // The other players (not this machine), in player-id order.
    virtual int peerCount() const = 0;
    virtual bool peer(int index, Peer& out) const = 0;

    // Bytes to one player (a guest can name only the host) or to every other player. Unreliable packets may be lost
    // or arrive out of order; reliable ones arrive, in order within their channel. False when it could not be sent.
    virtual bool send(uint8_t playerId, Channel channel, const uint8_t* data, size_t size, bool reliable) = 0;
    virtual bool sendToAll(Channel channel, const uint8_t* data, size_t size, bool reliable) = 0;
    // The next packet received, false when there is none. Called until it says so, once a frame.
    virtual bool poll(Message& out) = 0;

    // The session's clock in milliseconds.
    virtual uint64_t timeMilliseconds() const = 0;
};

// What a single-player run has: no session, nothing sent, nothing received.
class NoSession final : public Session {
public:
    bool active() const override { return false; }
    bool isHost() const override { return false; }
    uint8_t localPlayerId() const override { return kNoPlayer; }
    int peerCount() const override { return 0; }
    bool peer(int, Peer&) const override { return false; }
    bool send(uint8_t, Channel, const uint8_t*, size_t, bool) override { return false; }
    bool sendToAll(Channel, const uint8_t*, size_t, bool) override { return false; }
    bool poll(Message&) override { return false; }
    uint64_t timeMilliseconds() const override { return 0; }
};

}  // namespace coop
