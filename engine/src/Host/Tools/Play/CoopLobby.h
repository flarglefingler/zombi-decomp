#pragma once

#include <array>
#include <filesystem>
#include <functional>
#include <memory>
#include <utility>
#include <string>
#include <vector>

#include "Abi/Coop.h"
#include "Gear/Types.h"

namespace LyN::FIRe {
class Player;
}
namespace LyN::Input {
struct Input;
}
namespace Host::Network {
class CoopSession;
class Discovery;
}  // namespace Host::Network

// CoopLobby: the co-op session made from the menu (docs/after-finishing/coop.md 12.25), the host's side of the gamecode's
// coop::Lobby. The menu's CO-OP CAMPAIGN pages host, join and leave through it while the game runs; it makes the
// Network::CoopSession (and hands it to the player session, PlayerSession::coopSessionSet, as a --coop-host run's is), reads
// the lobby's own messages (the host's START), keeps the player's name in the config folder (coop_name.txt) and takes the
// keys of a line being typed so none reaches the game. To the gamecode it is also the coop::Session it was given at start-up:
// the calls go to the session it made, or to none. Ours: the original's multiplayer menu state (0x21) is empty on PC.
namespace Host::Tools {

class CoopLobby final : public coop::Lobby, public coop::Session {
public:
    // The character a key types (Host/Console/KeyText: the US layout's), for a run whose platform gives no typed text
    using KeyText = std::function<std::string(u8 virtualKey, bool shift)>;

    CoopLobby();
    ~CoopLobby() override;
    CoopLobby(const CoopLobby&) = delete;
    CoopLobby& operator=(const CoopLobby&) = delete;

    // The run's set-up (ZOMBI's window and headless mode give it; zd_play links no platform code): the config folder when
    // ZD_CONFIG_DIR is not set, the clipboard's writer, the
    // key-to-character map, and whether the session's clock is the wall clock (a window, a paced run)
    struct Services {
        std::filesystem::path configFolder;
        std::function<bool(const std::string&)> clipboard;
        std::function<std::string()> clipboardRead;  // its text, for Ctrl+V / Cmd+V in a typed line
        KeyText keyText;
        bool wallClock = false;
        u16 port = 0;  // HOST A GAME's port (0: coop::kDefaultPort): a test's
        std::filesystem::path logFolder;  // where the game's log files are (the window's: Platform::logDir)
        // The lobby uses the same UDP announcements on every platform.
        std::function<std::unique_ptr<Network::Discovery>()> discoveryMake;
    };
    void servicesSet(Services services);  // (the saved name read)
    // A test's build id in place of the build's own (--coop-build-id), to see a mismatch refused
    static void buildIdOverride(u64 id);

    // The frame's typed characters from the platform (the window's text input, its keyboard layout's); `given` false: none
    // came from the platform this frame and the keys are mapped instead
    void textSet(const std::string& text, bool given) {
        text_ = text;
        textGiven_ = given;
    }
    // Whether the window should deliver typed text (a line is being typed)
    bool wantsText() const { return typing_ == coop::Typing::Typing; }

    // Once a frame, after the session's update: the lobby's messages and the session's state read, the frame's keys to the
    // line being typed: true when they were taken (`input` is then left with none, so nothing leaks to the game; keys still
    // held from a line just ended stay out of it until let go)
    bool frame(LyN::Input::Input& input);
    void notice(const std::string& line);

    // coop::Lobby
    bool host(uint16_t port, int saveSlot, std::string* message) override;
    bool join(const std::string& address, std::string* message) override;
    void leave() override;
    coop::LobbyState state() const override { return state_; }
    std::string messageTake() override;
    std::string address() const override;
    bool addressCopy() override;
    int playerCount() const override;
    std::string playerName(int index) const override;
    bool start(const coop::LobbyStart& start) override;
    bool started(coop::LobbyStart& out) override;
    std::string name() const override { return name_; }
    void nameSet(const std::string& name) override;
    std::string version() const override;
    void typingBegin(const std::string& text, int maxLength) override;
    coop::Typing typing(std::string& text) const override;
    void typingEnd() override;

    void chatEvent(coop::ChatEvent event) override;
    void campaignIntroShow(bool visible) override { introVisible_ = visible; }
    void updateCampaignIntro(LyN::FIRe::Player& menu) const;
    bool hideIp() const override { return hideIp_; }
    void hideIpSet(bool on) override;
    bool freshLobby() const override;
    bool nameTagsOn() const override { return nameTagsOn_; }
    void nameTagsEnable(bool on) override;
    bool cheatsOn() const override { return cheats_ && isHost(); }
    void cheatsSet(bool on) override {
        if (state_ == coop::LobbyState::Hosting && isHost()) cheats_ = on;
    }
    bool logOn() const override { return logOn_; }
    void logSet(bool on) override;
    std::string logFolder() const override { return services_.logFolder.string(); }
    void lanSearch(bool on) override;
    int lanGameCount() const override { return int(lanGames_.size()); }
    bool lanGame(int index, coop::LanGame& out) const override;

    // The chat (coop.md 12.26): Y opens a line in a session, Enter says it, Esc drops it; a line goes through the host,
    // which names its sayer and tells everyone. The lines the overlay draws, oldest first, each with its alpha (shown for
    // 10 s, then fading out in 2; while a line is typed the last ones all shown, PageUp and PageDown scrolling them)
    struct ChatLine {
        std::string text;
        float alpha = 1.0f;
        bool system = false;  // a line about a player (joined, left, died, reborn), not one a player said
    };
    std::vector<ChatLine> chatLines() const;
    // The chat's line being typed, false when none is
    bool chatTyping(std::string& text) const;

    // coop::Session: the menu's session, or none
    void nameTagsSet(const coop::NameTag* tags, int count) override;
    int nameTagCount() const override;
    bool nameTag(int index, coop::NameTag& out) const override;
    bool active() const override;
    bool isHost() const override;
    uint8_t localPlayerId() const override;
    int peerCount() const override;
    bool peer(int index, coop::Peer& out) const override;
    bool send(uint8_t playerId, coop::Channel channel, const uint8_t* data, size_t size, bool reliable) override;
    bool sendToAll(coop::Channel channel, const uint8_t* data, size_t size, bool reliable) override;
    bool poll(coop::Message& out) override;
    uint64_t timeMilliseconds() const override;

private:
    std::filesystem::path nameFile() const;
    std::filesystem::path configFile(const char* name) const;
    u64 buildId() const;
    bool sessionMake(bool host, const std::string& address, uint16_t port, std::vector<u8> package,
                     std::string* message);
    void sessionDrop();
    void closedWith(const std::string& message);
    void startSend(uint8_t playerId, bool late = false, uint32_t serial = 0);
    uint32_t pendingJoins() const override;
    void admitGuest(uint8_t id, const std::vector<uint8_t>& package, uint32_t serial) override;
    uint32_t campaignId() const override { return campaignId_; }
    void startReceive(const std::vector<u8>& data);
    void typingKeys(const LyN::Input::Input& input);
    Network::CoopSession* live() const;  // the menu's session, or a --coop-host / --coop-join run's
    void lobbyMessages(Network::CoopSession& session);
    bool chatKeys(const LyN::Input::Input& input);  // (true: the chat's line was opened this frame)
    void chatPeersTell(Network::CoopSession& session);
    void chatAdd(const std::string& text, bool system);
    void chatTell(const std::string& text, bool system);  // the host: a line to everyone (and here)
    std::string nameOf(uint8_t playerId) const;
    Network::Discovery* discovery();  // (made on first use, none without the service)
    void lanAnnounce();  // the host: its lobby's record, again when it changed
    void lanPoll();  // the found and lost games of the search

    std::unique_ptr<Network::CoopSession> session_;
    coop::LobbyState state_ = coop::LobbyState::Idle;
    std::string message_;
    std::string name_;
    Services services_;
    u16 port_ = 0;
    void toggleSave(const char* name, bool on) const;
    bool hideIp_ = false;
    std::string joinedAddress_;
    bool introVisible_ = false;
    bool nameTagsOn_ = true;
    bool cheats_ = false;  // local to this hosted campaign
    bool logOn_ = false;  // the co-op log (logSet)

    // START: the host's choice (sent to each guest in once it is made), a guest's received
    coop::LobbyStart start_;
    bool startChosen_ = false;
    bool startReceived_ = false;
    uint32_t campaignId_ = 0;

    // The line being typed
    coop::Typing typing_ = coop::Typing::Off;
    std::string line_;
    size_t lineMax_ = 0;
    std::string text_;
    bool textGiven_ = false;
    std::array<bool, 256> keysBefore_{};
    bool filteringKeys_ = false;
    std::array<bool, 256> held_{};  // keys down while the line was typed, kept from the game until let go

    // The chat: its lines (the newest last, at most kChatKept), whether the typed line is the chat's, the scroll
    struct ChatEntry {
        std::string text;
        bool system = false;
        double saidAt = 0;  // seconds on the steady clock
    };
    std::vector<ChatEntry> chat_;
    bool chatOpen_ = false;
    size_t chatScroll_ = 0;
    // The host: the guests in as of the last frame (id, name), whose joining and leaving the chat tells
    uint64_t chatRosterRevision_ = 0;
    std::vector<std::pair<uint8_t, std::string>> chatPeers_;

    // The local network (coop.md 12.30): the discovery, the record announced (its text, to announce again only on a change),
    // whether the menu searches, and what it found (by the record's name)
    std::unique_ptr<Network::Discovery> discovery_;
    bool discoveryTried_ = false;
    int announcedPlayers_ = 0;  // zero until a host publishes its first record
    bool announcedPlaying_ = false;
    bool lanSearching_ = false;
    std::vector<coop::LanGame> lanGames_;
};

}  // namespace Host::Tools
