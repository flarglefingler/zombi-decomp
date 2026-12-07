#include "Tools/Play/CoopLobby.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"
#include "Input/Input.h"
#include "Network/CoopSession.h"
#include "Network/Discovery.h"
#include "Network/LocalAddress.h"
#include "SaveGame/SaveImplementation.h"
#include "Tools/Play/PlayerSession.h"

namespace Host::Tools {

namespace {

// [I] In the lobby, a player not heard from for this long is gone (its link died): the host frees its place and a guest is told,
// where the link's own timeout waits 20 to 60 s (for the level loads after START). Long enough for a window in the background
constexpr uint64_t kLobbySilenceMilliseconds = 10000;

// The lobby's message: START, then whether it is a new game and whether that is easy (Chicken)
constexpr u8 kStartPacket = Network::kLobbyFirstKind;

// The version of the profile's data file (SaveManager.cpp's kDataFileVersion)
constexpr u32 kProfileDataFileVersion = 2;

// The file in the config folder that keeps the player's co-op name
constexpr const char* kNameFile = "coop_name.txt";
// ... and the one that keeps the co-op log's switch ("1": on)
constexpr const char* kLogFile = "coop_log.txt";
constexpr const char* kLiftWaitsText =
    "The lift waits for everyone to be in it.";  // ChatEvent::LiftWaits (coop.md 12.71)

// The keys a typed line reads itself (Windows virtual keys)
constexpr int kKeyBackspace = 0x08;
constexpr int kKeyReturn = 0x0D;
constexpr int kKeyShift = 0x10;
constexpr int kKeyEscape = 0x1B;
constexpr int kKeyLeftShift = 0xA0;
constexpr int kKeyRightShift = 0xA1;
// ... and Ctrl+V / Cmd+V's (the Windows keys are the Mac's Command keys, Platform/Sdl/SdlInput.cpp)
constexpr int kKeyControl = 0x11;
constexpr int kKeyV = 0x56;
constexpr int kKeyLeftWindows = 0x5B;
constexpr int kKeyRightWindows = 0x5C;
constexpr int kKeyLeftControl = 0xA2;
constexpr int kKeyRightControl = 0xA3;

constexpr int kDecimalBase = 10;

// The chat's messages (coop.md 12.26), after START among the lobby's kinds: a guest's line to the host [kind, text], the
// host's line to everyone [kind, system, text], a guest's event to the host [kind, coop::ChatEvent]
constexpr u8 kChatSayPacket = Network::kLobbyFirstKind + 1;
constexpr u8 kChatLinePacket = Network::kLobbyFirstKind + 2;
constexpr u8 kChatEventPacket = Network::kLobbyFirstKind + 3;

// The chat [I] (ours: the PC game has no chat): Y opens a line, PageUp and PageDown scroll the lines while it is typed
constexpr int kKeyY = 0x59;
constexpr int kKeyPageUp = 0x21;
constexpr int kKeyPageDown = 0x22;
constexpr int kChatLength = 80;              // the most characters a line takes
constexpr size_t kChatKept = 50;             // the lines kept for the scroll
constexpr size_t kChatShown = 8;             // the lines shown at once
constexpr double kChatShowSeconds = 10.0;    // a line shown in full
constexpr double kChatFadeSeconds = 2.0;     // then faded out

double secondsNow() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

// A line's text from a message: its printable characters, at most a line's length (a peer's bytes are not trusted)
std::string chatText(const std::vector<u8>& data, size_t from) {
    std::string text;
    for (size_t i = from; i < data.size() && text.size() < size_t(kChatLength); i++)
        if (data[i] >= 0x20 && data[i] != 0x7F) text += char(data[i]);

    return text;
}

u64 g_buildIdOverride = 0;

// FNV-1a over the program's files (the executable and the gamecode's library beside it), in name order: two machines
// with the same build have the same bytes, so the same id
u64 programHash(const std::vector<std::filesystem::path>& folders) {
    u64 hash = 1469598103934665603ull;
    std::vector<std::filesystem::path> files;
    for (const std::filesystem::path& folder : folders) {
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(folder, error))
            if (entry.is_regular_file(error)) files.push_back(entry.path());
    }

    std::sort(files.begin(), files.end());
    std::vector<char> buffer(1 << 16);
    for (const std::filesystem::path& file : files) {
        std::ifstream in(file, std::ios::binary);
        while (in) {
            in.read(buffer.data(), std::streamsize(buffer.size()));
            for (std::streamsize i = 0; i < in.gcount(); i++) hash = (hash ^ u8(buffer[size_t(i)])) * 1099511628211ull;
        }
    }

    return hash;
}

// The last UTF-8 character of `text` removed
void dropLast(std::string& text) {
    if (text.empty()) return;
    size_t at = text.size() - 1;
    while (at > 0 && (u8(text[at]) & 0xC0) == 0x80) at--;
    text.resize(at);
}

}  // namespace

void CoopLobby::buildIdOverride(u64 id) { g_buildIdOverride = id; }

CoopLobby::CoopLobby() = default;

CoopLobby::~CoopLobby() { sessionDrop(); }

void CoopLobby::servicesSet(Services services) {
    services_ = std::move(services);
    name_.clear();
    std::ifstream in(nameFile());
    std::getline(in, name_);

    std::string log;
    std::ifstream logIn(configFile(kLogFile));
    std::getline(logIn, log);
    logOn_ = log == "1";
    Gear::traceForce(Gear::Channel::Coop, logOn_);
}

std::filesystem::path CoopLobby::configFile(const char* name) const {
    if (const char* folder = Gear::switchGet("ZD_CONFIG_DIR")) return std::filesystem::path(folder) / name;
    if (services_.configFolder.empty()) return {};

    return services_.configFolder / name;
}

std::filesystem::path CoopLobby::nameFile() const { return configFile(kNameFile); }

void CoopLobby::logSet(bool on) {
    logOn_ = on;
    Gear::traceForce(Gear::Channel::Coop, on);
    Gear::trace(Gear::Channel::Coop, "coop log %s\n", on ? "on" : "off");
    const std::filesystem::path file = configFile(kLogFile);
    if (file.empty()) return;

    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream out(file);
    out << (on ? "1" : "0") << "\n";
}

u64 CoopLobby::buildId() const {
    if (g_buildIdOverride) return g_buildIdOverride;
    if (!buildId_) buildId_ = programHash(services_.programFolders);

    return buildId_;
}

std::string CoopLobby::version() const {
    char text[32];
    std::snprintf(text, sizeof text, "build %08X", unsigned(buildId() >> 32));

    return text;
}

void CoopLobby::nameSet(const std::string& name) {
    name_ = name.substr(0, Network::kMaxPlayerNameLength);
    const std::filesystem::path file = nameFile();
    if (file.empty()) return;

    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream out(file);
    out << name_ << "\n";
    Gear::trace(Gear::Channel::Coop, "coop lobby name set \"%s\"\n", name_.c_str());
}

bool CoopLobby::sessionMake(bool host, const std::string& address, uint16_t port, std::vector<u8> package,
                            std::string* message) {
    sessionDrop();
    Network::CoopOptions options;
    options.host = host;
    options.port = port;
    options.address = address;
    options.playerName = name_;
    options.wallClock = services_.wallClock;
    options.buildId = buildId();
    options.package = std::move(package);

    std::string error;
    session_ = Network::CoopSession::start(options, &error);
    if (!session_) {
        if (message) *message = error;
        Gear::trace(Gear::Channel::Coop, "coop lobby could not start: %s\n", error.c_str());

        return false;
    }

    port_ = host ? session_->listeningPort() : port;
    PlayerSession::coopSessionSet(session_.get());
    message_.clear();
    start_ = {};
    startChosen_ = startReceived_ = false;
    startSentTo_.clear();

    return true;
}

void CoopLobby::sessionDrop() {
    // (a hosted lobby's record goes with it)
    if (discovery_ && !lanAnnounced_.empty()) {
        discovery_->withdraw();
        lanAnnounced_.clear();
        Gear::trace(Gear::Channel::Coop, "coop lan withdrawn\n");
    }
    if (!session_) return;
    PlayerSession::coopSessionSet(nullptr);
    session_.reset();
}

bool CoopLobby::host(uint16_t port, int saveSlot, std::string* message) {
    // The host's saved game is what a guest gets as it joins ("joining happens at a save"); a new game sends none
    std::vector<u8> package;
    if (saveSlot >= 0) {
        LyN::SaveGame::SaveImplementation files;
        if (!files.read(("ZombiU_data_" + std::to_string(saveSlot)).c_str(), package, kProfileDataFileVersion)) {
            if (message) *message = "The saved game could not be read.";

            return false;
        }
    }

    const uint16_t listen = port ? port : services_.port ? services_.port : coop::kDefaultPort;
    if (!sessionMake(true, {}, listen, std::move(package), message)) return false;

    state_ = coop::LobbyState::Hosting;
    session_->silenceLimitSet(kLobbySilenceMilliseconds);
    Gear::trace(Gear::Channel::Coop, "coop lobby hosting port=%u save=%d version=%s\n", unsigned(port_), saveSlot,
                version().c_str());

    return true;
}

bool CoopLobby::join(const std::string& text, std::string* message) {
    // "address[:port]": only what an address or a port is made of is kept (letters, digits, '.', '-', ':'), so a space or
    // an invisible character typed or pasted with it does not make it unresolvable
    std::string address;
    for (const char character : text)
        if (std::isalnum(u8(character)) || character == '.' || character == '-' || character == ':')
            address += character;
    uint16_t port = coop::kDefaultPort;
    if (const size_t colon = address.rfind(':'); colon != std::string::npos) {
        port = uint16_t(std::strtoul(address.c_str() + colon + 1, nullptr, kDecimalBase));
        address.resize(colon);
    }

    if (address.empty() || port == 0) {
        if (message) *message = "Type the host's address, as 192.168.1.20 or 192.168.1.20:27960.";

        return false;
    }

    if (!sessionMake(false, address, port, {}, message)) return false;

    state_ = coop::LobbyState::Joining;
    session_->silenceLimitSet(kLobbySilenceMilliseconds);
    Gear::trace(Gear::Channel::Coop, "coop lobby joining %s:%u version=%s\n", address.c_str(), unsigned(port),
                version().c_str());

    return true;
}

void CoopLobby::leave() {
    Gear::trace(Gear::Channel::Coop, "coop lobby left (was %d)\n", int(state_));
    sessionDrop();
    state_ = coop::LobbyState::Idle;
}

void CoopLobby::closedWith(const std::string& message) {
    if (state_ == coop::LobbyState::Closed) return;
    message_ = message;
    state_ = coop::LobbyState::Closed;
    Gear::trace(Gear::Channel::Coop, "coop lobby closed: %s\n", message.c_str());
}

std::string CoopLobby::messageTake() {
    std::string taken;
    taken.swap(message_);

    return taken;
}

void CoopLobby::notice(const std::string& line) {
    // The session's notices a player is told of (the others go to the log only); in play, the chat tells a guest too
    const bool playing = !session_ || state_ == coop::LobbyState::Started;
    if (line.rfind("join refused: ", 0) == 0) {
        closedWith("The host refused to let you in: " + line.substr(14));
    } else if (line == "the host ended the session") {
        if (playing) chatAdd("The host closed the session.", true);
        closedWith("The host closed the session.");
    } else if (line == "the connection to the host was lost") {
        if (playing) chatAdd("The connection to the host was lost.", true);
        closedWith("The connection to the host was lost.");
    }
}

std::string CoopLobby::address() const {
    const std::vector<std::string> addresses = Network::localAddresses();

    return (addresses.empty() ? std::string("127.0.0.1") : addresses.front()) + ":" + std::to_string(port_);
}

bool CoopLobby::addressCopy() {
    const std::string text = address();
    const bool copied = services_.clipboard && services_.clipboard(text);
    Gear::trace(Gear::Channel::Coop, "coop lobby address %s %s\n", text.c_str(), copied ? "copied" : "not copied");

    return copied;
}

int CoopLobby::playerCount() const { return session_ && session_->active() ? 1 + session_->peerCount() : 0; }

std::string CoopLobby::playerName(int index) const {
    if (!session_) return {};

    // Everyone in player-id order: this machine among the others
    std::vector<std::pair<u8, std::string>> everyone{{session_->localPlayerId(), name_}};
    for (int i = 0; i < session_->peerCount(); i++) {
        coop::Peer peer;
        if (session_->peer(i, peer)) everyone.push_back({peer.playerId, peer.name});
    }

    std::sort(everyone.begin(), everyone.end());
    if (index < 0 || size_t(index) >= everyone.size()) return {};
    const auto& [id, name] = everyone[size_t(index)];

    return name.empty() ? "Player" + std::to_string(id + 1) : name;
}

bool CoopLobby::start(const coop::LobbyStart& start) {
    if (!session_ || !session_->isHost() || state_ != coop::LobbyState::Hosting) return false;

    start_ = start;
    startChosen_ = true;
    state_ = coop::LobbyState::Started;
    session_->silenceLimitSet(0);  // the levels load now: the link's own timeout
    Gear::trace(Gear::Channel::Coop, "coop lobby start new=%d easy=%d players=%d\n", int(start.newGame),
                int(start.easy), playerCount());
    for (int i = 0; i < session_->peerCount(); i++) {
        coop::Peer peer;
        if (session_->peer(i, peer)) startSend(peer.playerId);
    }

    return true;
}

void CoopLobby::startSend(uint8_t playerId) {
    const u8 packet[3] = {kStartPacket, u8(start_.newGame), u8(start_.easy)};
    session_->send(playerId, coop::Channel::Events, packet, sizeof packet, true);
    startSentTo_.insert(playerId);
}

void CoopLobby::startReceive(const std::vector<u8>& data) {
    if (data.size() < 3 || state_ != coop::LobbyState::Joined) return;

    start_.newGame = data[1] != 0;
    start_.easy = data[2] != 0;

    // A continue: the guest's copy of the host's save goes in its own slot of the host's campaign
    if (!start_.newGame) {
        LyN::SaveGame::SaveImplementation files;
        const std::vector<u8>& package = session_->package();
        if (package.empty() || !files.write(("ZombiU_data_" + std::to_string(coop::kGuestSaveSlot)).c_str(),
                                            package.data(), u32(package.size()), kProfileDataFileVersion)) {
            closedWith("The host's saved game could not be kept here.");

            return;
        }
    }

    startReceived_ = true;
    state_ = coop::LobbyState::Started;
    session_->silenceLimitSet(0);  // the levels load now: the link's own timeout
    Gear::trace(Gear::Channel::Coop, "coop lobby start received new=%d easy=%d\n", int(start_.newGame),
                int(start_.easy));
}

bool CoopLobby::started(coop::LobbyStart& out) {
    if (!startReceived_) return false;

    startReceived_ = false;
    out = start_;

    return true;
}

void CoopLobby::typingBegin(const std::string& text, int maxLength) {
    line_ = text;
    lineMax_ = size_t(std::max(1, maxLength));
    typing_ = coop::Typing::Typing;
}

coop::Typing CoopLobby::typing(std::string& text) const {
    text = line_;

    return typing_;
}

void CoopLobby::typingEnd() { typing_ = coop::Typing::Off; }

void CoopLobby::typingKeys(const LyN::Input::Input& input) {
    const auto pressed = [&](int key) { return input.vk[size_t(key)] && !keysBefore_[size_t(key)]; };
    if (pressed(kKeyReturn)) {
        typing_ = coop::Typing::Entered;
        return;
    }

    if (pressed(kKeyEscape)) {
        typing_ = coop::Typing::Cancelled;
        return;
    }

    if (pressed(kKeyBackspace)) dropLast(line_);

    // The characters: the platform's typed text, or (none given) the keys' on a US layout [I]. With Ctrl or Cmd held a key
    // types nothing (a stray character of a shortcut never gets into the line); Ctrl+V or Cmd+V pastes the clipboard's text
    std::string typed;
    const bool command = input.vk[kKeyControl] || input.vk[kKeyLeftControl] || input.vk[kKeyRightControl] ||
                         input.vk[kKeyLeftWindows] || input.vk[kKeyRightWindows];
    if (command) {
        if (pressed(kKeyV) && services_.clipboardRead) typed = services_.clipboardRead();
    } else if (textGiven_) {
        typed = text_;
    } else if (services_.keyText) {
        const bool shift = input.vk[kKeyShift] || input.vk[kKeyLeftShift] || input.vk[kKeyRightShift];
        for (int key = 0; key < int(input.vk.size()); key++)
            if (pressed(key)) typed += services_.keyText(u8(key), shift);
    }

    for (const char character : typed) {
        if (u8(character) < 0x20 || u8(character) == 0x7F || line_.size() >= lineMax_) continue;
        line_ += character;
    }
}

bool CoopLobby::frame(LyN::Input::Input& input) {
    // The local network: the host's record kept up to date, the search's finds
    lanAnnounce();
    lanPoll();

    // The lobby's messages (the menu's session's, or a --coop-host / --coop-join run's: the chat is in both)
    Network::CoopSession* live = this->live();
    if (live) lobbyMessages(*live);
    if (live && live->active() && live->isHost())
        chatPeersTell(*live);
    else
        chatPeers_.clear();

    // The session's state
    if (session_) {
        if (state_ == coop::LobbyState::Joining && session_->joined() && session_->packageReady()) {
            state_ = coop::LobbyState::Joined;
            Gear::trace(Gear::Channel::Coop, "coop lobby joined as player %u\n", unsigned(session_->localPlayerId()));
        }

        // The host's START to a guest that came in after it
        if (startChosen_ && session_->isHost())
            for (int i = 0; i < session_->peerCount(); i++) {
                coop::Peer peer;
                if (session_->peer(i, peer) && !startSentTo_.count(peer.playerId)) startSend(peer.playerId);
            }

        if (!session_->isHost() && session_->state() == Network::SessionState::Ended)
            closedWith("The connection to the host was lost.");
    }

    // The chat's line: opened by Y, said or dropped as it ends (its Y not typed into it)
    const bool opened = chatKeys(input);

    // A line being typed takes the keys; the keys held when it ends stay away from the game until they are let go
    const bool typing = typing_ != coop::Typing::Off;
    if (typing && typing_ == coop::Typing::Typing && !opened) typingKeys(input);
    for (size_t key = 0; key < input.vk.size(); key++) {
        const bool down = input.vk[key];
        if (typing && down) held_[key] = true;
        if (!down) held_[key] = false;
        keysBefore_[key] = down;
        if (held_[key]) input.vk[key] = false;
    }

    if (!typing) return false;

    input.mouseButtons = 0;
    input.wheel = 0;
    for (io::XInputPad& pad : input.pads) pad.buttons = 0;

    return true;
}

Network::CoopSession* CoopLobby::live() const { return session_ ? session_.get() : PlayerSession::coopSessionLive(); }

void CoopLobby::lobbyMessages(Network::CoopSession& session) {
    coop::Message message;
    while (session.lobbyPoll(message)) {
        const std::vector<u8>& data = message.data;
        if (data.empty()) continue;

        const u8 kind = data[0];
        if (kind == kStartPacket && &session == session_.get() && !session.isHost()) {
            startReceive(data);
        } else if (kind == kChatSayPacket && session.isHost()) {
            const std::string text = chatText(data, 1);
            if (!text.empty()) chatTell(nameOf(message.from) + ": " + text, false);
        } else if (kind == kChatLinePacket && !session.isHost() && data.size() >= 2) {
            chatAdd(chatText(data, 2), data[1] != 0);
        } else if (kind == kChatEventPacket && session.isHost() && data.size() >= 2) {
            const coop::ChatEvent event = coop::ChatEvent(data[1]);
            if (event == coop::ChatEvent::Died) chatTell(nameOf(message.from) + " died", true);
            if (event == coop::ChatEvent::Reborn) chatTell(nameOf(message.from) + " was reborn", true);
            if (event == coop::ChatEvent::LiftWaits) chatTell(kLiftWaitsText, true);
        }
    }
}

// The host: who joined and who left since the last frame, told to everyone (by the host's own list of its guests)
void CoopLobby::chatPeersTell(Network::CoopSession& session) {
    std::vector<std::pair<uint8_t, std::string>> now;
    for (int i = 0; i < session.peerCount(); i++) {
        coop::Peer peer;
        if (session.peer(i, peer))
            now.push_back(
                {peer.playerId, peer.name.empty() ? "Player" + std::to_string(peer.playerId + 1) : peer.name});
    }

    const auto in = [](const std::vector<std::pair<uint8_t, std::string>>& list, uint8_t id) {
        return std::any_of(list.begin(), list.end(), [id](const auto& entry) { return entry.first == id; });
    };
    for (const auto& [id, name] : now)
        if (!in(chatPeers_, id)) chatTell(name + " joined", true);
    for (const auto& [id, name] : chatPeers_)
        if (!in(now, id)) chatTell(name + " left", true);
    chatPeers_ = std::move(now);
}

bool CoopLobby::chatKeys(const LyN::Input::Input& input) {
    Network::CoopSession* session = live();
    const bool on = session && session->active();
    const auto pressed = [&](int key) { return input.vk[size_t(key)] && !keysBefore_[size_t(key)]; };

    if (chatOpen_) {
        if (!on || typing_ == coop::Typing::Cancelled) {
            typingEnd();
            chatOpen_ = false;
            return false;
        }

        if (typing_ == coop::Typing::Entered) {
            const std::string text = line_;
            typingEnd();
            chatOpen_ = false;
            if (text.empty()) return false;
            if (session->isHost()) {
                chatTell(nameOf(session->localPlayerId()) + ": " + text, false);
            } else {
                std::vector<u8> packet{kChatSayPacket};
                packet.insert(packet.end(), text.begin(), text.end());
                session->send(coop::kHostPlayerId, coop::Channel::Events, packet.data(), packet.size(), true);
            }

            return false;
        }

        const size_t most = chat_.size() > kChatShown ? chat_.size() - kChatShown : 0;
        if (pressed(kKeyPageUp)) chatScroll_ = std::min(chatScroll_ + 1, most);
        if (pressed(kKeyPageDown) && chatScroll_ > 0) chatScroll_--;

        return false;
    }

    // Y in play opens it (never over a line the menu types, nor in the menu's lobby)
    if (!on || typing_ != coop::Typing::Off) return false;
    if (state_ != coop::LobbyState::Idle && state_ != coop::LobbyState::Started) return false;
    if (!pressed(kKeyY)) return false;

    chatOpen_ = true;
    chatScroll_ = 0;
    typingBegin({}, kChatLength);

    return true;
}

void CoopLobby::chatAdd(const std::string& text, bool system) {
    if (text.empty()) return;

    chat_.push_back({text, system, secondsNow()});
    if (chat_.size() > kChatKept) chat_.erase(chat_.begin());
    Gear::trace(Gear::Channel::Coop, "coop chat \"%s\"%s\n", text.c_str(), system ? " (system)" : "");
}

void CoopLobby::chatTell(const std::string& text, bool system) {
    chatAdd(text, system);
    Network::CoopSession* session = live();
    if (!session || !session->isHost()) return;

    std::vector<u8> packet{kChatLinePacket, u8(system)};
    packet.insert(packet.end(), text.begin(), text.end());
    session->sendToAll(coop::Channel::Events, packet.data(), packet.size(), true);
}

std::string CoopLobby::nameOf(uint8_t playerId) const {
    Network::CoopSession* session = live();
    std::string name;
    if (session && playerId == session->localPlayerId()) {
        name = session->localName();
    } else if (session) {
        for (int i = 0; i < session->peerCount(); i++) {
            coop::Peer peer;
            if (session->peer(i, peer) && peer.playerId == playerId) name = peer.name;
        }
    }

    return name.empty() ? "Player" + std::to_string(playerId + 1) : name;
}

void CoopLobby::chatEvent(coop::ChatEvent event) {
    Network::CoopSession* session = live();
    if (!session || !session->active()) return;

    if (session->isHost()) {
        const std::string name = nameOf(session->localPlayerId());
        if (event == coop::ChatEvent::LiftWaits)
            chatTell(kLiftWaitsText, true);
        else
            chatTell(name + (event == coop::ChatEvent::Died ? " died" : " was reborn"), true);
    } else {
        const u8 packet[2] = {kChatEventPacket, u8(event)};
        session->send(coop::kHostPlayerId, coop::Channel::Events, packet, sizeof packet, true);
    }
}

std::vector<CoopLobby::ChatLine> CoopLobby::chatLines() const {
    std::vector<ChatLine> lines;
    if (chatOpen_) {
        // While a line is typed: the last ones (by the scroll), all shown
        const size_t end = chat_.size() - std::min(chatScroll_, chat_.size());
        for (size_t i = end > kChatShown ? end - kChatShown : 0; i < end; i++)
            lines.push_back({chat_[i].text, 1.0f, chat_[i].system});

        return lines;
    }

    const double now = secondsNow();
    for (size_t i = chat_.size() > kChatShown ? chat_.size() - kChatShown : 0; i < chat_.size(); i++) {
        const double age = now - chat_[i].saidAt;
        if (age >= kChatShowSeconds + kChatFadeSeconds) continue;
        const float alpha = age < kChatShowSeconds ? 1.0f : float(1.0 - (age - kChatShowSeconds) / kChatFadeSeconds);
        lines.push_back({chat_[i].text, alpha, chat_[i].system});
    }

    return lines;
}

bool CoopLobby::chatTyping(std::string& text) const {
    if (!chatOpen_ || typing_ != coop::Typing::Typing) return false;
    text = line_;

    return true;
}

// --- coop::Session: the menu's session, or none ---

void CoopLobby::nameTagsSet(const coop::NameTag* tags, int count) {
    if (session_) session_->nameTagsSet(tags, count);
}

int CoopLobby::nameTagCount() const { return session_ ? session_->nameTagCount() : 0; }

bool CoopLobby::nameTag(int index, coop::NameTag& out) const { return session_ && session_->nameTag(index, out); }

bool CoopLobby::active() const { return session_ && session_->active(); }

bool CoopLobby::isHost() const { return session_ && session_->isHost(); }

uint8_t CoopLobby::localPlayerId() const { return session_ ? session_->localPlayerId() : coop::kNoPlayer; }

int CoopLobby::peerCount() const { return session_ ? session_->peerCount() : 0; }

bool CoopLobby::peer(int index, coop::Peer& out) const { return session_ && session_->peer(index, out); }

bool CoopLobby::send(uint8_t playerId, coop::Channel channel, const uint8_t* data, size_t size, bool reliable) {
    return session_ && session_->send(playerId, channel, data, size, reliable);
}

bool CoopLobby::sendToAll(coop::Channel channel, const uint8_t* data, size_t size, bool reliable) {
    return session_ && session_->sendToAll(channel, data, size, reliable);
}

bool CoopLobby::poll(coop::Message& out) { return session_ && session_->poll(out); }

uint64_t CoopLobby::timeMilliseconds() const { return session_ ? session_->timeMilliseconds() : 0; }

// The local network (docs/after-finishing/coop.md 12.30) [I]: a hosted lobby is a Bonjour record ("Alice's game", its port,
// the build, the players, whether START was chosen) until it is left; JOIN A GAME's search lists the records found
Network::Discovery* CoopLobby::discovery() {
    if (!discovery_ && !discoveryTried_ && services_.discoveryMake) discovery_ = services_.discoveryMake();
    discoveryTried_ = true;

    return discovery_.get();
}

void CoopLobby::lanAnnounce() {
    if (!session_ || !session_->isHost() || !session_->active()) return;

    Network::ServiceInfo record;
    record.name = (name_.empty() ? std::string("Player1") : name_) + "'s game";
    record.port = port_;
    char build[16];
    std::snprintf(build, sizeof build, "%08X", unsigned(buildId() >> 32));
    record.text = {
        {"version", build}, {"players", std::to_string(playerCount())}, {"playing", startChosen_ ? "1" : "0"}};
    std::string key = record.name + "|" + std::to_string(record.port);
    for (const auto& [field, value] : record.text) key += "|" + field + "=" + value;
    if (key == lanAnnounced_) return;

    Network::Discovery* lan = discovery();
    if (!lan) return;

    std::string error;
    if (!lan->announce(record, &error)) {
        Gear::trace(Gear::Channel::Coop, "coop lan announce failed: %s\n", error.c_str());
        lanAnnounced_ = key;  // (not tried again until it changes)
        return;
    }

    lanAnnounced_ = key;
    Gear::trace(Gear::Channel::Coop, "coop lan announced \"%s\" port=%u players=%s playing=%s\n", record.name.c_str(),
                unsigned(record.port), record.text["players"].c_str(), record.text["playing"].c_str());
}

void CoopLobby::lanSearch(bool on) {
    if (on == lanSearching_) return;

    lanSearching_ = on;
    lanGames_.clear();
    Network::Discovery* lan = discovery();
    if (!lan) return;

    if (!on) {
        lan->stopBrowsing();
        Gear::trace(Gear::Channel::Coop, "coop lan search off\n");
        return;
    }

    std::string error;
    if (!lan->browse(&error)) {
        Gear::trace(Gear::Channel::Coop, "coop lan search failed: %s\n", error.c_str());
        return;
    }

    Gear::trace(Gear::Channel::Coop, "coop lan search on\n");
}

void CoopLobby::lanPoll() {
    if (!lanSearching_ || !discovery_) return;

    std::vector<Network::DiscoveryEvent> events;
    discovery_->poll(events);
    char build[16];
    std::snprintf(build, sizeof build, "%08X", unsigned(buildId() >> 32));
    for (const Network::DiscoveryEvent& event : events) {
        const std::string& name = event.service.name;
        std::erase_if(lanGames_, [&](const coop::LanGame& game) { return game.name == name; });
        if (event.type == Network::DiscoveryEventType::Lost) {
            Gear::trace(Gear::Channel::Coop, "coop lan lost \"%s\"\n", name.c_str());
            continue;
        }

        const auto field = [&](const char* key) {
            const auto found = event.service.text.find(key);
            return found == event.service.text.end() ? std::string() : found->second;
        };
        coop::LanGame game;
        game.name = name;
        game.address = event.service.address + ":" + std::to_string(event.service.port);
        game.players = std::atoi(field("players").c_str());
        game.sameBuild = field("version") == build;
        game.playing = field("playing") == "1";
        lanGames_.push_back(game);
        Gear::trace(Gear::Channel::Coop, "coop lan found \"%s\" at %s players=%d same_build=%d playing=%d\n",
                    name.c_str(), game.address.c_str(), game.players, int(game.sameBuild), int(game.playing));
    }
}

bool CoopLobby::lanGame(int index, coop::LanGame& out) const {
    if (index < 0 || index >= int(lanGames_.size())) return false;

    out = lanGames_[size_t(index)];

    return true;
}

}  // namespace Host::Tools
