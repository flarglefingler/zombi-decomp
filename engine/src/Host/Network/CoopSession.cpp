#include "Network/CoopSession.h"

#include <cstdio>

#include "Network/EnetTransport.h"

namespace Host::Network {

namespace {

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

    SessionIdentity identity;
    identity.buildId = options.buildId;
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
    frameMilliseconds_ = frameMilliseconds;
    clockMilliseconds_ += frameMilliseconds;
    frames_++;
    if (link_) link_->setTick(frames_);

    std::vector<SessionEvent> events;
    session_->update(uint64_t(clockMilliseconds_), events);

    for (SessionEvent& event : events) {
        switch (event.type) {
            case SessionEventType::Received: {
                coop::Message message;
                message.from = event.playerId;
                message.channel = coop::Channel(uint8_t(event.channel));
                message.data = std::move(event.data);
                inbox_.push_back(std::move(message));
                break;
            }
            case SessionEventType::JoinAccepted:
                notices_.push_back("joined as player " + std::to_string(event.playerId));
                break;
            case SessionEventType::JoinRefused:
                refused_ = true;
                notices_.push_back(notice("join refused: %s", event.text));
                break;
            case SessionEventType::PlayerJoined:
                notices_.push_back(notice("player joined: %s", event.text));
                break;
            case SessionEventType::PlayerLeft:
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
}

bool CoopSession::active() const {
    const SessionState current = session_->state();

    return current == SessionState::Hosting || current == SessionState::Joined;
}

std::vector<PlayerInfo> CoopSession::others() const {
    std::vector<PlayerInfo> result;
    const uint8_t self = session_->localPlayerId();
    for (const PlayerInfo& info : session_->players()) {
        if (info.id != self) result.push_back(info);
    }

    return result;
}

int CoopSession::peerCount() const { return int(others().size()); }

bool CoopSession::peer(int index, coop::Peer& out) const {
    const std::vector<PlayerInfo> list = others();
    if (index < 0 || size_t(index) >= list.size()) return false;

    out = coop::Peer{};
    out.playerId = list[size_t(index)].id;
    out.name = list[size_t(index)].name;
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

bool CoopSession::poll(coop::Message& out) {
    if (inbox_.empty()) return false;

    out = std::move(inbox_.front());
    inbox_.pop_front();

    return true;
}

}  // namespace Host::Network
