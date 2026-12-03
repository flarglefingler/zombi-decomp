#include "Network/Session.h"

#include <algorithm>
#include <random>

namespace Host::Network {

namespace {

// The process's token for Hello: made once, at random, so a guest that joins again in the same run is known again (0 is no token)
uint64_t runToken() {
    static const uint64_t token = [] {
        std::random_device device;
        uint64_t made = 0;
        while (made == 0) made = (uint64_t(device()) << 32) ^ uint64_t(device());
        return made;
    }();
    return token;
}

}  // namespace

const char* reasonName(ReasonCode reason) {
    switch (reason) {
        case ReasonCode::None:
            return "None";
        case ReasonCode::ProtocolVersion:
            return "ProtocolVersion";
        case ReasonCode::DataFingerprint:
            return "DataFingerprint";
        case ReasonCode::BuildMismatch:
            return "BuildMismatch";
        case ReasonCode::SessionFull:
            return "SessionFull";
        case ReasonCode::Malformed:
            return "Malformed";
        case ReasonCode::Timeout:
            return "Timeout";
        case ReasonCode::HostQuit:
            return "HostQuit";
        case ReasonCode::Left:
            return "Left";
        case ReasonCode::ConnectionLost:
            return "ConnectionLost";
    }
    return "Unknown";
}

std::string reasonText(ReasonCode reason) {
    switch (reason) {
        case ReasonCode::None:
            return "no reason";
        case ReasonCode::ProtocolVersion:
            return "the host and you run different versions of the co-op protocol";
        case ReasonCode::DataFingerprint:
            return "the game data is not the same as the host's";
        case ReasonCode::BuildMismatch:
            return "the host runs a different build of the game";
        case ReasonCode::SessionFull:
            return "the session is full";
        case ReasonCode::Malformed:
            return "a message could not be read";
        case ReasonCode::Timeout:
            return "no answer in time";
        case ReasonCode::HostQuit:
            return "the host ended the session";
        case ReasonCode::Left:
            return "the player left";
        case ReasonCode::ConnectionLost:
            return "the connection was lost";
    }
    return "unknown reason";
}

bool playerNameIsValid(const std::string& name) {
    if (name.size() > kMaxPlayerNameLength) return false;
    for (const char character : name) {
        const unsigned char byte = static_cast<unsigned char>(character);
        if (byte < 0x20 || byte == 0x7F) return false;
    }
    return true;
}

Session::Session(std::unique_ptr<Transport> transport, const SessionIdentity& identity)
    : transport_(std::move(transport)), identity_(identity) {
    identity_.maxPlayers = std::clamp(identity_.maxPlayers, 1, kMaxPlayers);
    if (identity_.token == 0) identity_.token = runToken();
}

void Session::silenceLimitSet(uint64_t milliseconds) {
    silenceLimitMilliseconds_ = milliseconds;
    // counted from now: a player is not dropped for a silence from before the limit
    hostHeardMilliseconds_ = nowMilliseconds_;
    for (Remote& remote : remotes_) remote.heardMilliseconds = nowMilliseconds_;
}

void Session::pingAndListen(std::vector<SessionEvent>& out) {
    if (nowMilliseconds_ - pingedMilliseconds_ >= kPingPeriodMilliseconds) {
        pingedMilliseconds_ = nowMilliseconds_;
        const std::vector<uint8_t> ping = MessageWriter(static_cast<uint8_t>(MessageType::Ping)).finish();
        if (state_ == SessionState::Hosting) {
            for (const Remote& remote : remotes_)
                if (remote.greeted) sendMessage(remote.peer, Channel::Control, ping, false);
        } else if (state_ == SessionState::Joined) {
            sendMessage(hostPeer_, Channel::Control, ping, false);
        }
    }

    if (silenceLimitMilliseconds_ == 0 || state_ != SessionState::Joined) return;
    if (nowMilliseconds_ - hostHeardMilliseconds_ > silenceLimitMilliseconds_)
        guestEnd(SessionEventType::ConnectionLost, ReasonCode::ConnectionLost, reasonText(ReasonCode::ConnectionLost),
                 out);
}

Session::~Session() {
    if (state_ == SessionState::Hosting || state_ == SessionState::Joined) leave();
    transport_->shutdown();
}

void Session::restart() {
    transport_->shutdown();
    remotes_.clear();
    guestPlayers_.clear();
    hostPeer_ = kInvalidPeer;
    localId_ = kNoPlayer;
    joinClockStarted_ = false;
    state_ = SessionState::Idle;
}

bool Session::host(uint16_t port, std::string* error) {
    if (state_ != SessionState::Idle && state_ != SessionState::Ended) {
        if (error) *error = "the session is already running";
        return false;
    }
    restart();
    // A few more connections than players, so a refused guest is told why instead of being left outside
    const uint32_t maxPeers = static_cast<uint32_t>(identity_.maxPlayers) + 4;
    if (!transport_->listen(port, maxPeers, error)) return false;
    state_ = SessionState::Hosting;
    return true;
}

bool Session::join(const Address& address, std::string* error) {
    if (state_ != SessionState::Idle && state_ != SessionState::Ended) {
        if (error) *error = "the session is already running";
        return false;
    }
    restart();
    hostPeer_ = transport_->connect(address, error);
    if (hostPeer_ == kInvalidPeer) return false;
    state_ = SessionState::Joining;
    return true;
}

void Session::leave() {
    if (state_ == SessionState::Joined) {
        MessageWriter writer(static_cast<uint8_t>(MessageType::Leave));
        sendMessage(hostPeer_, Channel::Control, writer.finish(), true);
        // (out before the disconnect: ENet's drops what is still queued for a peer it disconnects)
        transport_->flush();
        transport_->disconnect(hostPeer_, static_cast<uint32_t>(ReasonCode::Left));
    } else if (state_ == SessionState::Joining) {
        transport_->disconnect(hostPeer_, static_cast<uint32_t>(ReasonCode::Left));
    } else if (state_ == SessionState::Hosting) {
        MessageWriter writer(static_cast<uint8_t>(MessageType::HostQuit));
        writer.u8(static_cast<uint8_t>(ReasonCode::HostQuit));
        const std::vector<uint8_t> packet = writer.finish();
        for (const Remote& remote : remotes_)
            if (remote.greeted) sendMessage(remote.peer, Channel::Control, packet, true);
        // (out before the disconnects: ENet's drops what is still queued for a peer it disconnects)
        transport_->flush();
        for (const Remote& remote : remotes_)
            transport_->disconnect(remote.peer, static_cast<uint32_t>(ReasonCode::HostQuit));
        remotes_.clear();
    } else {
        return;
    }
    transport_->flush();
    state_ = SessionState::Ended;
}

void Session::flush() { transport_->flush(); }

void Session::update(uint64_t nowMilliseconds, std::vector<SessionEvent>& events) {
    nowMilliseconds_ = nowMilliseconds;
    if (state_ == SessionState::Idle) return;
    if (state_ == SessionState::Joining && !joinClockStarted_) {
        joinClockStarted_ = true;
        joinStartedMilliseconds_ = nowMilliseconds;
    }
    pending_.clear();
    transport_->poll(pending_);
    for (const Event& event : pending_) {
        if (state_ == SessionState::Hosting) {
            hostHandle(event, events);
        } else {
            guestHandle(event, events);
        }
    }
    pingAndListen(events);
    if (state_ == SessionState::Hosting) {
        hostCheckTimeouts(events);
    } else if (state_ == SessionState::Joining &&
               nowMilliseconds - joinStartedMilliseconds_ > kJoinTimeoutMilliseconds) {
        guestEnd(SessionEventType::JoinRefused, ReasonCode::Timeout, "the host did not answer", events);
    }
    transport_->flush();
}

uint8_t Session::localPlayerId() const {
    if (state_ == SessionState::Hosting) return kHostPlayerId;
    if (state_ == SessionState::Joined) return localId_;
    return kNoPlayer;
}

std::vector<PlayerInfo> Session::players() const {
    std::vector<PlayerInfo> result;
    if (state_ == SessionState::Hosting) {
        result.push_back({kHostPlayerId, identity_.playerName.empty() ? "Host" : identity_.playerName});
        for (const Remote& remote : remotes_) {
            if (remote.greeted) result.push_back({remote.playerId, remote.name});
        }
        std::sort(result.begin(), result.end(),
                  [](const PlayerInfo& left, const PlayerInfo& right) { return left.id < right.id; });
    } else if (state_ == SessionState::Joined) {
        result = guestPlayers_;
    }
    return result;
}

bool Session::playerStatistics(uint8_t playerId, PeerStatistics& out) const {
    if (state_ == SessionState::Hosting) {
        for (const Remote& remote : remotes_) {
            if (remote.greeted && remote.playerId == playerId) return transport_->peerStatistics(remote.peer, out);
        }
        return false;
    }
    if (state_ == SessionState::Joined && playerId == kHostPlayerId) return transport_->peerStatistics(hostPeer_, out);
    return false;
}

bool Session::sendMessage(PeerId peer, Channel channel, const std::vector<uint8_t>& packet, bool reliable) {
    if (packet.empty()) return false;
    return transport_->send(peer, channel, packet.data(), packet.size(), reliable);
}

std::vector<uint8_t> Session::applicationPacket(uint8_t from, const uint8_t* data, size_t size) const {
    MessageWriter writer(static_cast<uint8_t>(MessageType::Application));
    writer.u8(from);
    writer.bytes(data, size);
    return writer.finish();
}

bool Session::send(uint8_t playerId, Channel channel, const uint8_t* data, size_t size, bool reliable) {
    if (state_ == SessionState::Hosting) {
        Remote* guest = findGuest(playerId);
        if (guest == nullptr) return false;
        return sendMessage(guest->peer, channel, applicationPacket(kHostPlayerId, data, size), reliable);
    }
    if (state_ == SessionState::Joined && playerId == kHostPlayerId) {
        return sendMessage(hostPeer_, channel, applicationPacket(localId_, data, size), reliable);
    }
    return false;
}

bool Session::sendToAll(Channel channel, const uint8_t* data, size_t size, bool reliable) {
    if (state_ == SessionState::Hosting) {
        const std::vector<uint8_t> packet = applicationPacket(kHostPlayerId, data, size);
        bool all = !packet.empty();
        for (const Remote& remote : remotes_) {
            if (remote.greeted) all = sendMessage(remote.peer, channel, packet, reliable) && all;
        }
        return all;
    }
    return send(kHostPlayerId, channel, data, size, reliable);
}

void Session::guestEnd(SessionEventType type, ReasonCode reason, const std::string& text,
                       std::vector<SessionEvent>& out) {
    SessionEvent event;
    event.type = type;
    event.reason = reason;
    event.text = text;
    out.push_back(std::move(event));
    transport_->disconnect(hostPeer_, static_cast<uint32_t>(reason));
    state_ = SessionState::Ended;
}

void Session::guestHandle(const Event& event, std::vector<SessionEvent>& out) {
    if (event.peer != hostPeer_ || state_ == SessionState::Ended) return;
    hostHeardMilliseconds_ = nowMilliseconds_;
    if (event.type == EventType::Connected) {
        MessageWriter hello(static_cast<uint8_t>(MessageType::Hello));
        hello.u16(identity_.protocolVersion);
        hello.u64(identity_.buildId);
        hello.bytes(identity_.dataFingerprint.data(), identity_.dataFingerprint.size());
        hello.string(identity_.playerName);
        hello.u64(identity_.token);
        if (!sendMessage(hostPeer_, Channel::Control, hello.finish(), true)) {
            guestEnd(SessionEventType::JoinRefused, ReasonCode::Malformed, "the player name is too long", out);
        }
    } else if (event.type == EventType::Disconnected) {
        if (state_ == SessionState::Joining) {
            guestEnd(SessionEventType::JoinRefused, ReasonCode::Timeout, "could not reach the host", out);
        } else if (event.reason == static_cast<uint32_t>(ReasonCode::HostQuit)) {
            // (the host's disconnect names its quit when its HostQuit message did not come first)
            guestEnd(SessionEventType::HostQuit, ReasonCode::HostQuit, reasonText(ReasonCode::HostQuit), out);
        } else {
            guestEnd(SessionEventType::ConnectionLost, ReasonCode::ConnectionLost,
                     reasonText(ReasonCode::ConnectionLost), out);
        }
    } else {
        guestReceive(event, out);
    }
}

void Session::guestReceive(const Event& event, std::vector<SessionEvent>& out) {
    MessageReader reader(event.data.data(), event.data.size());
    const bool control = event.channel == Channel::Control;
    const MessageType type = static_cast<MessageType>(reader.type());
    auto malformed = [&]() {
        guestEnd(state_ == SessionState::Joining ? SessionEventType::JoinRefused : SessionEventType::ConnectionLost,
                 ReasonCode::Malformed, "the host sent a message that could not be read", out);
    };
    if (!reader.valid()) return malformed();

    if (type == MessageType::Welcome && control && state_ == SessionState::Joining) {
        const uint8_t localId = reader.u8();
        const uint8_t count = reader.u8();
        std::vector<PlayerInfo> players;
        for (uint8_t index = 0; index < count && reader.valid() && index < kMaxPlayers; ++index) {
            PlayerInfo info;
            info.id = reader.u8();
            info.name = reader.string(kMaxPlayerNameLength);
            players.push_back(std::move(info));
        }
        bool known = false;
        for (const PlayerInfo& info : players) known = known || info.id == localId;
        if (!reader.valid() || !reader.atEnd() || count > kMaxPlayers || localId == kHostPlayerId ||
            localId >= kMaxPlayers || !known) {
            return malformed();
        }
        localId_ = localId;
        guestPlayers_ = players;
        state_ = SessionState::Joined;
        SessionEvent accepted;
        accepted.type = SessionEventType::JoinAccepted;
        accepted.playerId = localId;
        accepted.players = std::move(players);
        out.push_back(std::move(accepted));
    } else if (type == MessageType::Refuse && control && state_ == SessionState::Joining) {
        const ReasonCode reason = static_cast<ReasonCode>(reader.u8());
        const std::string text = reader.string(kMaxStringLength);
        if (!reader.valid() || !reader.atEnd()) return malformed();
        guestEnd(SessionEventType::JoinRefused, reason, text, out);
    } else if (type == MessageType::PlayerJoined && control && state_ == SessionState::Joined) {
        PlayerInfo info;
        info.id = reader.u8();
        info.name = reader.string(kMaxPlayerNameLength);
        if (!reader.valid() || !reader.atEnd() || info.id == kHostPlayerId || info.id >= kMaxPlayers)
            return malformed();
        guestPlayers_.push_back(info);
        SessionEvent joined;
        joined.type = SessionEventType::PlayerJoined;
        joined.playerId = info.id;
        joined.text = info.name;
        out.push_back(std::move(joined));
    } else if (type == MessageType::PlayerLeft && control && state_ == SessionState::Joined) {
        const uint8_t id = reader.u8();
        const ReasonCode reason = static_cast<ReasonCode>(reader.u8());
        if (!reader.valid() || !reader.atEnd()) return malformed();
        SessionEvent left;
        left.type = SessionEventType::PlayerLeft;
        left.playerId = id;
        left.reason = reason;
        for (auto player = guestPlayers_.begin(); player != guestPlayers_.end(); ++player) {
            if (player->id != id) continue;
            left.text = player->name;
            guestPlayers_.erase(player);
            break;
        }
        out.push_back(std::move(left));
    } else if (type == MessageType::Ping && control && state_ == SessionState::Joined) {
        if (!reader.atEnd()) return malformed();
    } else if (type == MessageType::HostQuit && control && state_ == SessionState::Joined) {
        reader.u8();
        if (!reader.valid() || !reader.atEnd()) return malformed();
        guestEnd(SessionEventType::HostQuit, ReasonCode::HostQuit, reasonText(ReasonCode::HostQuit), out);
    } else if (type == MessageType::Application && state_ == SessionState::Joined) {
        const uint8_t from = reader.u8();
        std::vector<uint8_t> payload = reader.rest();
        if (!reader.valid() || from >= kMaxPlayers) return malformed();
        SessionEvent received;
        received.type = SessionEventType::Received;
        received.playerId = from;
        received.channel = event.channel;
        received.data = std::move(payload);
        out.push_back(std::move(received));
    } else {
        malformed();
    }
}

}  // namespace Host::Network
