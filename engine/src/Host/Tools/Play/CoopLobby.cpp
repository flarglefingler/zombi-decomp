#include "Tools/Play/CoopLobby.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <cstring>
#include <random>

#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"
#include "FIRe/DisplayList/MovieClip.h"
#include "FIRe/FIRePlayer.h"
#include "FIRe/Movie.h"
#include "FIRe/TextLayout.h"
#include "Input/Input.h"
#include "Network/CoopSession.h"
#include "coop_build.h"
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
// Local display and logging preferences ("1": on)
constexpr const char* kHideIpFile = "coop_hide_ip.txt";
constexpr const char* kTagsFile = "coop_nametags.txt";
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

// The chat's messages (coop.md 12.26), shared by the lobby and gameplay: a guest's line to the host [kind, text], the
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

// The last UTF-8 character of `text` removed
void dropLast(std::string& text) {
    if (text.empty()) return;
    size_t at = text.size() - 1;
    while (at > 0 && (u8(text[at]) & 0xC0) == 0x80) at--;
    text.resize(at);
}

// Reuse Hello's token for a retry after the guest process exits. A different address
// gets a fresh token, so two unrelated hosts never receive the same identifier.
u64 reconnectToken(const std::filesystem::path& file, const std::string& address, uint16_t port) {
    if (file.empty()) return 0;

    const auto endpoint = address + ":" + std::to_string(port);
    std::string last;
    u64 token = 0;
    {
        std::ifstream in(file);
        if (in >> last >> token && last == endpoint && token != 0) return token;
    }

    std::random_device random;
    token = (u64(random()) << 32) | random();
    if (!token) return 0;
    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream out(file);
    out << endpoint << " " << token << "\n";
    return out ? token : 0;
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
    std::string tags;
    std::ifstream tagsIn(configFile(kTagsFile));
    std::getline(tagsIn, tags);
    nameTagsOn_ = tags != "0";
    std::string privacy;
    std::ifstream privacyIn(configFile(kHideIpFile));
    std::getline(privacyIn, privacy);
    hideIp_ = privacy == "1";
    Gear::traceForce(Gear::Channel::CoopEvent, logOn_);
}

std::filesystem::path CoopLobby::configFile(const char* name) const {
    if (const char* folder = Gear::switchGet("ZD_CONFIG_DIR")) return std::filesystem::path(folder) / name;
    if (services_.configFolder.empty()) return {};

    return services_.configFolder / name;
}

std::filesystem::path CoopLobby::nameFile() const { return configFile(kNameFile); }

void CoopLobby::logSet(bool on) {
    logOn_ = on;
    Gear::traceForce(Gear::Channel::CoopEvent, on);
    Gear::trace(Gear::Channel::CoopEvent, "coop log %s\n", on ? "on" : "off");
    toggleSave(kLogFile, on);
}

// HUD_MENU's list owns the left column. Keep this text on a separate depth so
// selection changes never reset it or interfere with the menu's hit targets.
void CoopLobby::updateCampaignIntro(LyN::FIRe::Player& menu) const {
    using namespace LyN::FIRe;
    auto& root = menu.root();
    const bool lobby = state_ == coop::LobbyState::Hosting || state_ == coop::LobbyState::Joined;
    constexpr auto name = "_coopCampaignIntro";
    auto* layer = root.childByName(name);
    if (!introVisible_ && !lobby) {
        if (layer) root.removeChild(layer->depth());
        return;
    }
    const auto& movie = menu.movie();
    if (movie.fonts().empty()) return;
    if (!layer) {
        static const SpriteDef empty;
        auto clip = std::make_unique<MovieClip>(movie, 0, empty, nullptr);
        clip->setName(name);
        layer = root.addChild(std::move(clip), std::max(kScriptDepthOffset, root.highestDepth() + 1));
    }
    if (!layer || layer->kind() != DisplayObject::Kind::MovieClip) return;
    auto& clip = static_cast<MovieClip&>(*layer);

    // TextField retains its definition. HUD_MENU always uses the same stage and font table.
    static const EditTextDef style = [&] {
        EditTextDef def;
        def.flags = EditTextDef::kHasFont | EditTextDef::kHasTextColor | EditTextDef::kNoSelect |
                    EditTextDef::kReadOnly | EditTextDef::kMultiline | EditTextDef::kWordWrap;
        def.fontId = movie.fonts().front().id;
        for (const auto& font : movie.fonts())
            if (font.name == "FetteMitD") def.fontId = font.id;
        def.height = movie.stage().yMax / 31;
        def.bounds = {0, movie.stage().xMax * 42 / 100, 0, movie.stage().yMax * 7 / 10};
        def.color = {255, 255, 255, 255};
        return def;
    }();
    static const EditTextDef chatStyle = [] {
        auto def = style;
        def.height = style.height * 4 / 5;
        return def;
    }();
    const auto& format = lobby ? chatStyle : style;
    auto text = [&](int depth) -> TextField& {
        if (auto* child = clip.childAt(depth)) return static_cast<TextField&>(*child);
        auto field = std::make_unique<TextField>(movie, 0, format);
        const int offset = depth == 1 ? format.height / 14 : 0;
        field->setTranslation(movie.stage().xMax * 53 / 100 + offset, movie.stage().yMax * 19 / 100 + offset);
        if (depth == 1) {
            ColorTransform dark;
            dark.mult[0] = dark.mult[1] = dark.mult[2] = 0;
            field->setColorTransform(dark);
        }
        return static_cast<TextField&>(*clip.addChild(std::move(field), depth));
    };
    auto& body = text(2);
    if (!lobby) {
        if (!body.text().empty()) return;
        body.setText("Play with up to 4 players as you venture through the labyrinth of London's streets and "
                     "underground canals, abandoned by the outside world and overrun by the infected.\n\n"
                     "Scavenge for supplies and weapons, explore the forgotten corners of London, and fight "
                     "together against the ever-growing horde of undead.\n\n"
                     "Resources are scarce, danger lurks around every corner, and survival is never guaranteed. "
                     "Work together, watch each other's backs, and make every decision count.\n\n"
                     "Death is permanent, and every mistake could cost you everything. How long will you survive?\n\n" +
                     version());
    } else {
        // Keep the latest messages visible while waiting. Leave room for the prompt even
        // when a long player name or message wraps onto another line.
        const size_t end = chat_.size() - std::min(chatScroll_, chat_.size());
        size_t first = end > kChatShown ? end - kChatShown : 0;
        std::string value = "LOBBY CHAT\n\n";
        for (size_t i = first; i < end; ++i) value += chat_[i].text + "\n";
        value += chatOpen_ ? "\n> " + line_ + "_" : "\n[Y] Chat";
        if (body.text() == value) return;
        body.setText(value);
        while (first < end && menu.layout(body).textHeight * 20 > format.bounds.yMax) {
            value.erase(sizeof("LOBBY CHAT\n\n") - 1, chat_[first++].text.size() + 1);
            body.setText(value);
        }
    }
    text(1).setText(body.text());
}

bool CoopLobby::freshLobby() const {
    // A continue transfers its profile before Joined. A new game has no package.
    return session_ && (state_ == coop::LobbyState::Hosting || state_ == coop::LobbyState::Joined) &&
           session_->package().empty();
}

void CoopLobby::hideIpSet(bool on) {
    hideIp_ = on;
    toggleSave(kHideIpFile, on);
}

void CoopLobby::nameTagsEnable(bool on) {
    nameTagsOn_ = on;
    toggleSave(kTagsFile, on);
}

void CoopLobby::toggleSave(const char* name, bool on) const {
    const std::filesystem::path file = configFile(name);
    if (file.empty()) return;

    std::error_code error;
    std::filesystem::create_directories(file.parent_path(), error);
    std::ofstream out(file);
    out << (on ? "1" : "0") << "\n";
}

u64 CoopLobby::buildId() const { return g_buildIdOverride ? g_buildIdOverride : ZD_COOP_BUILD_ID; }

std::string CoopLobby::version() const {
    char text[32];
    std::snprintf(text, sizeof text, "BUILD %016llX", static_cast<unsigned long long>(buildId()));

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
    Gear::trace(Gear::Channel::CoopEvent, "coop lobby name set \"%s\"\n", name_.c_str());
}

bool CoopLobby::sessionMake(bool host, const std::string& address, uint16_t port, std::vector<u8> package,
                            std::string* message) {
    sessionDrop();
    Network::CoopOptions options;
    options.host = host;
    options.port = port;
    options.address = address;
    options.playerName = name_;
    if (!host) options.reconnectToken = reconnectToken(configFile("coop_reconnect.txt"), address, port);
    options.wallClock = services_.wallClock;
    options.buildId = buildId();
    options.package = std::move(package);

    std::string error;
    session_ = Network::CoopSession::start(options, &error);
    if (!session_) {
        if (message) *message = hideIp_ && !host ? "Cannot connect. Check the host address and port." : error;
        Gear::trace(Gear::Channel::CoopEvent, "coop lobby could not start: %s\n", hideIp_ ? "[hidden]" : error.c_str());

        return false;
    }

    port_ = host ? session_->listeningPort() : port;
    PlayerSession::coopSessionSet(session_.get());
    message_.clear();
    start_ = {};
    startChosen_ = startReceived_ = false;
    campaignId_ = 0;

    return true;
}

void CoopLobby::sessionDrop() {
    cheats_ = false;
    // (a hosted lobby's record goes with it)
    if (discovery_ && announcedPlayers_ != 0) {
        discovery_->withdraw();
        announcedPlayers_ = 0;
        Gear::trace(Gear::Channel::CoopEvent, "coop lan withdrawn\n");
    }
    if (!session_) return;
    if (chatOpen_) typingEnd();
    chat_.clear();
    chatRosterRevision_ = 0;
    chatPeers_.clear();
    chatScroll_ = 0;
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

    // A new campaign must not inherit a previous guest's inventory, even with the same host name.
    if (saveSlot < 0) {
        campaignId_ = std::random_device{}() | 1u;
    } else {
        LyN::SaveGame::SaveImplementation files;
        std::vector<u8> id;
        if (files.read("ZombiU_coopcampaign", id, 0) && id.size() == sizeof campaignId_)
            std::memcpy(&campaignId_, id.data(), sizeof campaignId_);
    }
    state_ = coop::LobbyState::Hosting;
    session_->silenceLimitSet(kLobbySilenceMilliseconds);
    Gear::trace(Gear::Channel::CoopEvent, "coop lobby hosting port=%u save=%d version=%s\n", unsigned(port_), saveSlot,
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
        char* end = nullptr;
        const auto value = std::strtoul(address.c_str() + colon + 1, &end, kDecimalBase);
        port = *end || value > UINT16_MAX ? 0 : uint16_t(value);
        address.resize(colon);
    }

    if (address.empty() || address.find(':') != std::string::npos || port == 0) {
        if (message) *message = "Enter a valid host IP or IP:port.";

        return false;
    }

    if (!sessionMake(false, address, port, {}, message)) return false;

    joinedAddress_ = address + ":" + std::to_string(port);
    state_ = coop::LobbyState::Joining;
    session_->silenceLimitSet(kLobbySilenceMilliseconds);
    Gear::trace(Gear::Channel::CoopEvent, "coop lobby joining %s version=%s\n",
                hideIp_ ? "[hidden]" : joinedAddress_.c_str(), version().c_str());

    return true;
}

void CoopLobby::leave() {
    Gear::trace(Gear::Channel::CoopEvent, "coop lobby left (was %d)\n", int(state_));
    sessionDrop();
    state_ = coop::LobbyState::Idle;
}

void CoopLobby::closedWith(const std::string& message) {
    if (state_ == coop::LobbyState::Closed) return;
    message_ = message;
    state_ = coop::LobbyState::Closed;
    Gear::trace(Gear::Channel::CoopEvent, "coop lobby closed: %s\n", message.c_str());
}

std::string CoopLobby::messageTake() {
    std::string taken;
    taken.swap(message_);

    return taken;
}

void CoopLobby::notice(const std::string& line) {
    // The session's notices a player is told of (the others go to the log only); in play, the chat tells a guest too
    const bool playing = !session_ || state_ == coop::LobbyState::Started;
    if (line == "join refused: the host did not answer") {
        closedWith("No reply. Check the host's IP and UDP port.");
    } else if (line.rfind("join refused: the host runs build ", 0) == 0) {
        closedWith("Join refused. Your builds don't match.");
    } else if (line.rfind("join refused: ", 0) == 0) {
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
    const std::string text = state_ == coop::LobbyState::Joined ? joinedAddress_ : address();
    const bool copied = services_.clipboard && services_.clipboard(text);
    Gear::trace(Gear::Channel::CoopEvent, "coop lobby address %s %s\n", hideIp_ ? "[hidden]" : text.c_str(),
                copied ? "copied" : "not copied");

    return copied;
}

int CoopLobby::playerCount() const { return session_ && session_->active() ? 1 + session_->peerCount() : 0; }

std::string CoopLobby::playerName(int index) const {
    if (!session_) return {};

    // Everyone in player-id order: this machine among the others
    std::vector<std::pair<u8, std::string>> everyone{{session_->localPlayerId(), session_->localName()}};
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
    session_->deferJoins();
    state_ = coop::LobbyState::Started;
    session_->silenceLimitSet(0);  // the levels load now: the link's own timeout
    Gear::trace(Gear::Channel::CoopEvent, "coop lobby start new=%d easy=%d players=%d\n", int(start.newGame),
                int(start.easy), playerCount());
    for (int i = 0; i < session_->peerCount(); i++) {
        coop::Peer peer;
        if (session_->peer(i, peer)) startSend(peer.playerId);
    }

    return true;
}

uint32_t CoopLobby::pendingJoins() const { return session_ && startChosen_ ? session_->pendingJoins() : 0; }

void CoopLobby::admitGuest(uint8_t id, const std::vector<u8>& package, uint32_t serial) {
    if (id >= coop::kMaxPlayers || !(pendingJoins() & (1u << id))) return;
    session_->packageSend(id, package);
    startSend(id, true, serial);
}

void CoopLobby::startSend(uint8_t playerId, bool late, uint32_t serial) {
    // Same reliable channel as the profile. Both supported platforms use little-endian u32s.
    u8 packet[12] = {kStartPacket, u8(!late && start_.newGame), u8(start_.easy), u8(late)};
    std::memcpy(packet + 4, &serial, sizeof serial);
    std::memcpy(packet + 8, &campaignId_, sizeof campaignId_);
    session_->send(playerId, coop::Channel::Events, packet, sizeof packet, true);
}

void CoopLobby::startReceive(const std::vector<u8>& data) {
    if (data.size() != 12 || state_ != coop::LobbyState::Joined) return;

    start_.newGame = data[1] != 0;
    start_.late = data[3] != 0;
    std::memcpy(&start_.areaSerial, data.data() + 4, sizeof start_.areaSerial);
    std::memcpy(&campaignId_, data.data() + 8, sizeof campaignId_);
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

    if (chatOpen_) typingEnd();
    startReceived_ = true;
    state_ = coop::LobbyState::Started;
    session_->silenceLimitSet(0);  // the levels load now: the link's own timeout
    Gear::trace(Gear::Channel::CoopEvent, "coop lobby start received new=%d easy=%d\n", int(start_.newGame),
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
    // The menu must never consume a chat Enter or Esc as a name/address edit.
    if (chatOpen_) return coop::Typing::Typing;
    text = line_;
    return typing_;
}

void CoopLobby::typingEnd() {
    typing_ = coop::Typing::Off;
    chatOpen_ = false;
    chatScroll_ = 0;
}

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
    // Keep the edge detector current in solo play, without consuming any input. Finish suppressing
    // keys held over from a text field before taking this shortcut.
    Network::CoopSession* live = this->live();
    if (!live && !lanSearching_ && typing_ == coop::Typing::Off && !filteringKeys_ && !chatOpen_) {
        keysBefore_ = input.vk;
        return false;
    }

    // The local network: the host's record kept up to date, the search's finds
    lanAnnounce();
    lanPoll();

    // The lobby's messages (the menu's session's, or a --coop-host / --coop-join run's: the chat is in both)
    // The final package chunk and START can arrive in one pump. Promote the guest before draining START.
    if (session_ && state_ == coop::LobbyState::Joining && session_->joined() && session_->packageReady()) {
        state_ = coop::LobbyState::Joined;
        Gear::trace(Gear::Channel::CoopEvent, "coop lobby joined as player %u\n", unsigned(session_->localPlayerId()));
    }
    if (live) lobbyMessages(*live);
    if (live && live->active() && live->isHost())
        chatPeersTell(*live);
    else
        chatPeers_.clear();

    // The session's state
    if (session_) {
        if (!session_->isHost() && session_->state() == Network::SessionState::Ended)
            closedWith("The connection to the host was lost.");
    }

    // The chat's line: opened by Y, said or dropped as it ends (its Y not typed into it)
    const bool opened = chatKeys(input);

    // A line being typed takes the keys; the keys held when it ends stay away from the game until they are let go
    const bool typing = typing_ != coop::Typing::Off;
    if (typing && typing_ == coop::Typing::Typing && !opened) typingKeys(input);
    filteringKeys_ = false;
    for (size_t key = 0; key < input.vk.size(); key++) {
        const bool down = input.vk[key];
        if (typing && down) held_[key] = true;
        if (!down) held_[key] = false;
        keysBefore_[key] = down;
        if (held_[key]) {
            filteringKeys_ = true;
            input.vk[key] = false;
        }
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
    if (chatRosterRevision_ == session.rosterRevision()) return;
    chatRosterRevision_ = session.rosterRevision();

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
            return false;
        }

        if (typing_ == coop::Typing::Entered) {
            const std::string text = line_;
            typingEnd();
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

    // Y opens chat once connected, unless the menu is editing another field.
    if (!on || typing_ != coop::Typing::Off) return false;
    if (state_ != coop::LobbyState::Idle && state_ != coop::LobbyState::Started &&
        state_ != coop::LobbyState::Hosting && state_ != coop::LobbyState::Joined)
        return false;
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
    Gear::trace(Gear::Channel::CoopEvent, "coop chat \"%s\"%s\n", text.c_str(), system ? " (system)" : "");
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
        if (event == coop::ChatEvent::Saved) {
            LyN::SaveGame::SaveImplementation files;
            if (campaignId_ &&
                !files.write("ZombiU_coopcampaign", reinterpret_cast<const u8*>(&campaignId_), sizeof campaignId_, 0))
                chatTell("Could not save the co-op campaign ID.", true);
            else
                chatTell("Game saved.", true);
        } else if (event == coop::ChatEvent::LiftWaits)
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

// The local network (docs/after-finishing/coop.md 12.30) [I]: a hosted lobby is a LAN record ("Alice's game", its port,
// the build, the players, whether START was chosen) until it is left; JOIN A GAME's search lists the records found
Network::Discovery* CoopLobby::discovery() {
    if (!discovery_ && !discoveryTried_ && services_.discoveryMake) discovery_ = services_.discoveryMake();
    discoveryTried_ = true;

    return discovery_.get();
}

void CoopLobby::lanAnnounce() {
    if (!session_ || !session_->isHost() || !session_->active()) return;

    // Name, build and port are fixed for the life of a hosted session.
    const int players = playerCount();
    if (players == announcedPlayers_ && startChosen_ == announcedPlaying_) return;

    Network::ServiceInfo record;
    record.name = (session_->localName().empty() ? std::string("Player1") : session_->localName()) + "'s game";
    record.port = port_;
    const std::string build = version();
    record.text = {{"version", build}, {"players", std::to_string(players)}, {"playing", startChosen_ ? "1" : "0"}};
    Network::Discovery* lan = discovery();
    if (!lan) return;

    std::string error;
    // Retry even a failed announcement only when the record changes.
    announcedPlayers_ = players;
    announcedPlaying_ = startChosen_;
    if (!lan->announce(record, &error)) {
        Gear::trace(Gear::Channel::CoopEvent, "coop lan announce failed: %s\n", error.c_str());
        return;
    }

    Gear::trace(Gear::Channel::CoopEvent, "coop lan announced \"%s\" port=%u players=%s playing=%s\n",
                record.name.c_str(), unsigned(record.port), record.text["players"].c_str(),
                record.text["playing"].c_str());
}

void CoopLobby::lanSearch(bool on) {
    if (on == lanSearching_) return;

    lanSearching_ = on;
    lanGames_.clear();
    Network::Discovery* lan = discovery();
    if (!lan) return;

    if (!on) {
        lan->stopBrowsing();
        Gear::trace(Gear::Channel::CoopEvent, "coop lan search off\n");
        return;
    }

    std::string error;
    if (!lan->browse(&error)) {
        closedWith("LAN search unavailable. Use Join by Address.");
        Gear::trace(Gear::Channel::CoopEvent, "coop lan search failed: %s\n", error.c_str());
        return;
    }

    Gear::trace(Gear::Channel::CoopEvent, "coop lan search on\n");
}

void CoopLobby::lanPoll() {
    if (!discovery_ || (!lanSearching_ && announcedPlayers_ == 0)) return;

    std::vector<Network::DiscoveryEvent> events;
    discovery_->poll(events);
    if (!lanSearching_ || events.empty()) return;
    const std::string build = version();
    for (const Network::DiscoveryEvent& event : events) {
        const std::string& name = event.service.name;
        const std::string endpoint = event.service.address + ":" + std::to_string(event.service.port);
        const auto existing = std::find_if(lanGames_.begin(), lanGames_.end(), [&](const coop::LanGame& game) {
            return event.service.address.empty() ? game.name == name : game.address == endpoint;
        });
        if (event.type == Network::DiscoveryEventType::Lost) {
            if (existing != lanGames_.end()) lanGames_.erase(existing);
            Gear::trace(Gear::Channel::CoopEvent, "coop lan lost \"%s\"\n", name.c_str());
            continue;
        }

        const auto field = [&](const char* key) {
            const auto found = event.service.text.find(key);
            return found == event.service.text.end() ? std::string() : found->second;
        };
        coop::LanGame game;
        game.name = name;
        game.address = endpoint;
        game.players = std::atoi(field("players").c_str());
        game.sameBuild = field("version") == build;
        game.playing = field("playing") == "1";
        if (existing == lanGames_.end())
            lanGames_.push_back(game);
        else
            *existing = game;
        Gear::trace(Gear::Channel::CoopEvent, "coop lan found \"%s\" at %s players=%d same_build=%d playing=%d\n",
                    name.c_str(), hideIp_ ? "[hidden]" : game.address.c_str(), game.players, int(game.sameBuild),
                    int(game.playing));
    }
}

bool CoopLobby::lanGame(int index, coop::LanGame& out) const {
    if (index < 0 || index >= int(lanGames_.size())) return false;

    out = lanGames_[size_t(index)];

    return true;
}

}  // namespace Host::Tools
