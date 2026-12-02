#include "Tools/Play/CoopLobby.h"

#include <algorithm>
#include <cstdio>
#include <fstream>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"
#include "Input/Input.h"
#include "Network/CoopSession.h"
#include "Network/LocalAddress.h"
#include "SaveGame/SaveImplementation.h"
#include "Tools/Play/PlayerSession.h"

namespace Host::Tools {

namespace {

// The lobby's message: START, then whether it is a new game and whether that is easy (Chicken)
constexpr u8 kStartPacket = Network::kLobbyFirstKind;

// The version of the profile's data file (SaveManager.cpp's kDataFileVersion)
constexpr u32 kProfileDataFileVersion = 2;

// The file in the config folder that keeps the player's co-op name
constexpr const char* kNameFile = "coop_name.txt";

// The keys a typed line reads itself (Windows virtual keys)
constexpr int kKeyBackspace = 0x08;
constexpr int kKeyReturn = 0x0D;
constexpr int kKeyShift = 0x10;
constexpr int kKeyEscape = 0x1B;
constexpr int kKeyLeftShift = 0xA0;
constexpr int kKeyRightShift = 0xA1;

constexpr int kDecimalBase = 10;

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
}

std::filesystem::path CoopLobby::nameFile() const {
    if (const char* folder = Gear::switchGet("ZD_CONFIG_DIR")) return std::filesystem::path(folder) / kNameFile;
    if (services_.configFolder.empty()) return {};

    return services_.configFolder / kNameFile;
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
    Gear::trace(Gear::Channel::Coop, "coop lobby hosting port=%u save=%d version=%s\n", unsigned(port_), saveSlot,
                version().c_str());

    return true;
}

bool CoopLobby::join(const std::string& text, std::string* message) {
    // "address[:port]"
    std::string address = text;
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
    // The session's notices a player is told of (the others go to the log only)
    if (line.rfind("join refused: ", 0) == 0)
        closedWith("The host refused to let you in: " + line.substr(14));
    else if (line == "the host ended the session")
        closedWith("The host closed the session.");
    else if (line == "the connection to the host was lost")
        closedWith("The connection to the host was lost.");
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

    // The characters: the platform's typed text, or (none given) the keys' on a US layout [I]
    std::string typed;
    if (textGiven_) {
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
    // The lobby's messages and the session's state
    if (session_) {
        coop::Message message;
        while (session_->lobbyPoll(message))
            if (!message.data.empty() && message.data[0] == kStartPacket && !session_->isHost())
                startReceive(message.data);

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

    // A line being typed takes the keys; the keys held when it ends stay away from the game until they are let go
    const bool typing = typing_ != coop::Typing::Off;
    if (typing && typing_ == coop::Typing::Typing) typingKeys(input);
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

}  // namespace Host::Tools
