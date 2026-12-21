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
    State = 2,    // unreliable: positions and animation states, about 30 a second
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

// The name the host registers the lobby under (docs/after-finishing/coop.md 12.25): the menu's co-op pages make, join and
// leave a session through it while the game runs, where a --coop-host / --coop-join run has its session before the game starts
constexpr const char* kLobbyInterface = "coop::Lobby";

// [I] The port a host listens on and a guest's address names when it gives none (ours: any free UDP port would do)
constexpr uint16_t kDefaultPort = 27960;

// Where the lobby stands
enum class LobbyState : uint8_t {
    Idle,      // no session
    Hosting,   // this machine hosts: guests can join, START not chosen yet
    Joining,   // a guest: connecting, or in and waiting for the host's save
    Joined,    // a guest: in, the host's save here, waiting for the host's START
    Started,   // START chosen (the host) or received (a guest): the game loads
    Closed,  // the session is over (refused, the host closed it, the link lost): message() says why; leave() goes Idle
};

// What the host's START asks of everyone: a new game, or the host's saved game (a guest continues its copy of it)
struct LobbyStart {
    bool newGame = true;
    bool easy = false;  // a new game's Chicken (easy) mode
    bool late = false;
    uint32_t areaSerial = 0;  // the area already contained in a live join package
};

// What happened to this machine's player that the chat tells everyone (docs/after-finishing/coop.md 12.26)
// (LiftWaits, the host's: a lift's button that waits for every player, coop.md 12.71)
enum class ChatEvent : uint8_t { Died, Reborn, LiftWaits, Saved };

// A game hosted on the local network, as JOIN A GAME's search finds it (docs/after-finishing/coop.md 12.30)
struct LanGame {
    std::string name;  // what the host calls it ("Alice's game")
    std::string address;  // "address:port", for join
    int players = 0;  // in the session, the host included
    bool sameBuild = true;  // false: the host runs another build (a join would be refused)
    bool playing = false;  // the host has chosen START (a guest joining now comes into the game)
};

// A line being typed (the name, the address, a chat line): the text so far, and whether Enter or Esc ended it
enum class Typing : uint8_t { Off, Typing, Entered, Cancelled };

class Lobby {
public:
    virtual ~Lobby() = default;

    // Hosts on `port` (0: kDefaultPort). `saveSlot` is the host's saved game a guest gets as it joins (-1: a new game, none
    // sent). False with the reason in `message`.
    virtual bool host(uint16_t port, int saveSlot, std::string* message) = 0;
    // Joins "address[:port]" (no port: kDefaultPort). False with the reason in `message`.
    virtual bool join(const std::string& address, std::string* message) = 0;
    // Ends this machine's part of the session: a host's guests are told it closed, a guest leaves politely
    virtual void leave() = 0;

    virtual LobbyState state() const = 0;
    // The last thing to tell the player (a refusal's reason, "the host closed the session"), taken: empty when none
    virtual std::string messageTake() = 0;

    // The host's address for a guest to type ("192.168.1.20:27960"), and its copy to the clipboard (false: none copied)
    virtual std::string address() const = 0;
    virtual bool addressCopy() = 0;

    // Everyone in the session, this machine included, in player-id order: a name ("Player2" for one not given)
    virtual int playerCount() const = 0;
    virtual std::string playerName(int index) const = 0;

    // The host: START for everyone (later joiners get it as they come in). A guest: true once, when the host's START came;
    // a continue's copy of the host's save is then in kGuestSaveSlot
    virtual bool start(const LobbyStart& start) = 0;
    virtual bool started(LobbyStart& out) = 0;

    // This player's name (the config's; empty: none set, the session's "PlayerN" stands)
    virtual std::string name() const = 0;
    virtual void nameSet(const std::string& name) = 0;

    // The build this is (a short text the menu shows; a guest of another build is refused)
    virtual std::string version() const = 0;

    // A line typed: begun with its text, read each frame until Enter or Esc ends it (the keys go to it, never the game,
    // while it is on); off again with typingEnd
    virtual void typingBegin(const std::string& text, int maxLength) = 0;
    virtual Typing typing(std::string& text) const = 0;
    virtual void typingEnd() = 0;

    // The chat's system line about this machine's player ("Alice died", "Alice was reborn"), told to everyone
    // The menu host defers a late connection until the game can snapshot a playable area.
    virtual uint32_t pendingJoins() const { return 0; }
    virtual void admitGuest(uint8_t, const std::vector<uint8_t>&, uint32_t) {}
    virtual uint32_t campaignId() const { return 0; }

    virtual void chatEvent(ChatEvent event) = 0;

    // The co-op log (coop.md 12.29): the session's lines written into the game's log file, for a bug report; kept in the
    // config folder. The folder the log files are in (empty: none is kept by this run)
    virtual void campaignIntroShow(bool visible) = 0;
    virtual bool hideIp() const = 0;
    virtual void hideIpSet(bool on) = 0;
    virtual bool freshLobby() const = 0;
    virtual bool nameTagsOn() const = 0;
    virtual void nameTagsEnable(bool on) = 0;
    virtual bool cheatsOn() const = 0;
    virtual void cheatsSet(bool on) = 0;
    virtual bool logOn() const = 0;
    virtual void logSet(bool on) = 0;
    virtual std::string logFolder() const = 0;

    // The local network's games (coop.md 12.30): a hosted lobby announces itself until it is left; a search, on while the
    // menu's list is shown, finds the others' (empty: none found yet, or no search)
    virtual void lanSearch(bool on) = 0;
    virtual int lanGameCount() const = 0;
    virtual bool lanGame(int index, LanGame& out) const = 0;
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
