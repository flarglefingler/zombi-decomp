#include "Network/CoopSession.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

#include "Network/EnetTransport.h"

namespace Host::Network {

namespace {

// The host reserves 0xF0 for the join package, followed by a start and byte count or a chunk.
constexpr uint8_t kPackageMagic = 0xF0;
constexpr uint8_t kPackageStart = 1;
constexpr uint8_t kPackageChunk = 2;
constexpr size_t kPackageChunkBytes = 16000;
constexpr uint32_t kPackageMaxBytes = 16u << 20;

void put32(std::vector<uint8_t>& out, uint32_t value) {
    for (int i = 0; i < 4; i++) out.push_back(uint8_t(value >> (8 * i)));
}

uint32_t get32(const uint8_t* at) {
    return uint32_t(at[0]) | uint32_t(at[1]) << 8 | uint32_t(at[2]) << 16 | uint32_t(at[3]) << 24;
}

std::string notice(const char* format, const std::string& text) {
    char buffer[256];
    std::snprintf(buffer, sizeof buffer, format, text.c_str());

    return buffer;
}

}  // namespace

std::unique_ptr<CoopSession> CoopSession::start(const CoopOptions& options, std::string* error) {
    std::unique_ptr<CoopSession> coop(new CoopSession());

    std::unique_ptr<Transport> transport = std::make_unique<EnetTransport>();
    if (options.simulate) {
        SimulatedLinkConfig simulation = options.simulation;
        simulation.millisecondsPerTick = coop->frameMilliseconds_;
        auto simulated = std::make_unique<SimulatedLink>(std::move(transport), simulation);
        coop->link_ = simulated.get();
        transport = std::move(simulated);
    }

    coop->package_ = options.package;
    coop->wallClock_ = options.wallClock;
    coop->localName_ = options.playerName;

    SessionIdentity identity;
    identity.buildId = options.buildId;
    identity.token = options.reconnectToken;
    identity.dataFingerprint.fill(options.fingerprintByte);
    identity.playerName = options.playerName;
    coop->session_ = std::make_unique<Network::Session>(std::move(transport), identity);

    if (options.host) {
        if (!coop->session_->host(options.port, error)) return nullptr;
    } else if (!coop->session_->join(Address{options.address, options.port}, error)) {
        return nullptr;
    }

    return coop;
}

void CoopSession::update(double frameMilliseconds) {
    if (wallClock_) {
        const double nowWall = double(std::chrono::duration_cast<std::chrono::microseconds>(
                                          std::chrono::steady_clock::now().time_since_epoch())
                                          .count()) /
                               1000.0;
        if (lastWallMilliseconds_ >= 0.0) frameMilliseconds = nowWall - lastWallMilliseconds_;
        lastWallMilliseconds_ = nowWall;
    }

    frameMilliseconds_ = frameMilliseconds;
    clockMilliseconds_ += frameMilliseconds;
    frames_++;
    if (link_) link_->setTick(frames_);

    events_.clear();
    session_->update(uint64_t(clockMilliseconds_), events_);

    // Only membership and connection events change the roster. A frame of pose packets can reuse it.
    bool rosterChanged = false;
    for (SessionEvent& event : events_) {
        if (event.type != SessionEventType::Received) rosterChanged = true;
        switch (event.type) {
            case SessionEventType::Received:
                messageReceive(event);
                break;
            case SessionEventType::JoinAccepted:
                notices_.push_back("joined as player " + std::to_string(event.playerId));
                break;
            case SessionEventType::JoinRefused:
                refused_ = true;
                notices_.push_back(notice("join refused: %s", event.text));
                break;
            case SessionEventType::PlayerJoined:
                notices_.push_back(notice("player joined: %s", event.text));
                if (session_->isHost()) {
                    if (deferJoins_)
                        pendingJoins_ |= 1u << event.playerId;
                    else
                        packageSend(event.playerId, package_);
                }
                break;
            case SessionEventType::PlayerLeft:
                if (session_->isHost()) pendingJoins_ &= ~(1u << event.playerId);
                notices_.push_back(notice("player left: %s", event.text));
                break;
            case SessionEventType::HostQuit:
                notices_.push_back("the host ended the session");
                break;
            case SessionEventType::ConnectionLost:
                notices_.push_back("the connection to the host was lost");
                break;
        }
    }

    if (rosterChanged) {
        ++rosterRevision_;
        peers_ = session_->players();
        std::erase_if(peers_, [this](const PlayerInfo& player) { return player.id == localPlayerId(); });
    }
}

void CoopSession::messageReceive(SessionEvent& event) {
    if (event.data.empty()) return;
    const uint8_t kind = event.data.front();
    if (kind == kPackageMagic) {
        if (!isHost()) packageReceive(event.data);
        return;
    }

    coop::Message message;
    message.from = event.playerId;
    message.channel = coop::Channel(uint8_t(event.channel));
    message.data = std::move(event.data);
    if (kind >= kLobbyFirstKind)
        lobbyInbox_.push_back(std::move(message));
    else if (kind > kPackageMagic)
        layerInbox_.push_back(std::move(message));
    else
        inbox_.push_back(std::move(message));
}

// The host sends a guest its package: a start (the size), then the chunks, reliable and in order on the events channel
void CoopSession::packageSend(uint8_t playerId, const std::vector<uint8_t>& package) {
    pendingJoins_ &= ~(1u << playerId);
    // (no package: a start of size 0, so a guest knows there is none to wait for)
    std::vector<uint8_t> start{kPackageMagic, kPackageStart};
    put32(start, uint32_t(package.size()));
    session_->send(playerId, Channel::Events, start.data(), start.size(), true);

    if (package.empty()) return;
    std::vector<uint8_t> chunk{kPackageMagic, kPackageChunk};
    chunk.reserve(2 + std::min(kPackageChunkBytes, package.size()));
    for (size_t at = 0; at < package.size(); at += kPackageChunkBytes) {
        const size_t count = std::min(kPackageChunkBytes, package.size() - at);
        chunk.resize(2);
        chunk.insert(chunk.end(), package.data() + at, package.data() + at + count);
        session_->send(playerId, Channel::Events, chunk.data(), chunk.size(), true);
    }

    notices_.push_back("package sent: " + std::to_string(package.size()) + " bytes");
}

bool CoopSession::packageReceive(const std::vector<uint8_t>& data) {
    if (data.size() < 2) return false;

    if (data[1] == kPackageStart) {
        package_.clear();
        packageReady_ = false;
        packageExpected_ = 0;
        if (data.size() != 6) return false;
        const uint32_t expected = get32(data.data() + 2);
        if (expected > kPackageMaxBytes) return false;

        packageExpected_ = expected;
        package_.reserve(expected);
        packageReady_ = packageExpected_ == 0;

        return true;
    }

    if (data[1] != kPackageChunk || packageReady_ || !packageExpected_) return false;
    const size_t count = data.size() - 2;
    if (!count || count > kPackageChunkBytes || count > packageExpected_ - package_.size()) return false;

    package_.insert(package_.end(), data.begin() + 2, data.end());
    if (package_.size() == packageExpected_) {
        packageReady_ = true;
        notices_.push_back("package received: " + std::to_string(package_.size()) + " bytes");
    }

    return true;
}

bool CoopSession::active() const {
    const SessionState current = session_->state();

    return current == SessionState::Hosting || current == SessionState::Joined;
}

int CoopSession::peerCount() const { return int(peers_.size()); }

bool CoopSession::peer(int index, coop::Peer& out) const {
    if (index < 0 || size_t(index) >= peers_.size()) return false;

    const PlayerInfo& player = peers_[size_t(index)];
    out = coop::Peer{};
    out.playerId = player.id;
    out.name = player.name;
    out.isHost = out.playerId == kHostPlayerId;

    PeerStatistics statistics;
    if (session_->playerStatistics(out.playerId, statistics)) {
        out.roundTripMilliseconds = statistics.roundTripMilliseconds;
        out.lossFraction = statistics.lossFraction;
    }

    return true;
}

bool CoopSession::send(uint8_t playerId, coop::Channel channel, const uint8_t* data, size_t size, bool reliable) {
    return session_->send(playerId, Channel(uint8_t(channel)), data, size, reliable);
}

bool CoopSession::sendToAll(coop::Channel channel, const uint8_t* data, size_t size, bool reliable) {
    return session_->sendToAll(Channel(uint8_t(channel)), data, size, reliable);
}

bool CoopSession::layerPoll(coop::Message& out) {
    if (layerInbox_.empty()) return false;

    out = std::move(layerInbox_.front());
    layerInbox_.pop_front();

    return true;
}

bool CoopSession::poll(coop::Message& out) {
    if (inbox_.empty()) return false;

    out = std::move(inbox_.front());
    inbox_.pop_front();

    return true;
}

}  // namespace Host::Network
