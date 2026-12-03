// The host's side of Session (Session.h): who connects, the handshake's checks, who is in, who leaves.

#include <algorithm>
#include <cstdio>

#include "Network/Session.h"

namespace Host::Network {

namespace {

std::string fingerprintStart(const Fingerprint& fingerprint) {
    char text[16];
    std::snprintf(text, sizeof(text), "%02x%02x%02x%02x", fingerprint[0], fingerprint[1], fingerprint[2],
                  fingerprint[3]);
    return text;
}

}  // namespace

Session::Remote* Session::findRemote(PeerId peer) {
    for (Remote& remote : remotes_) {
        if (remote.peer == peer) return &remote;
    }
    return nullptr;
}

Session::Remote* Session::findGuest(uint8_t playerId) {
    for (Remote& remote : remotes_) {
        if (remote.greeted && remote.playerId == playerId) return &remote;
    }
    return nullptr;
}

int Session::greetedCount() const {
    int count = 0;
    for (const Remote& remote : remotes_) count += remote.greeted ? 1 : 0;
    return count;
}

uint8_t Session::freePlayerId() const {
    for (int candidate = 1; candidate < identity_.maxPlayers; ++candidate) {
        bool taken = false;
        for (const Remote& remote : remotes_) taken = taken || (remote.greeted && remote.playerId == candidate);
        if (!taken) return static_cast<uint8_t>(candidate);
    }
    return kNoPlayer;
}

void Session::hostHandle(const Event& event, std::vector<SessionEvent>& out) {
    if (event.type == EventType::Connected) {
        Remote remote;
        remote.peer = event.peer;
        remote.connectedAtMilliseconds = nowMilliseconds_;
        remote.heardMilliseconds = nowMilliseconds_;
        remotes_.push_back(remote);
    } else if (event.type == EventType::Disconnected) {
        Remote* remote = findRemote(event.peer);
        if (remote != nullptr) hostRemove(*remote, ReasonCode::ConnectionLost, false, out);
    } else {
        if (Remote* remote = findRemote(event.peer)) remote->heardMilliseconds = nowMilliseconds_;
        hostReceive(event, out);
    }
}

void Session::hostViolation(Remote& remote, std::vector<SessionEvent>& out) {
    transport_->disconnect(remote.peer, static_cast<uint32_t>(ReasonCode::Malformed));
    hostRemove(remote, ReasonCode::Malformed, false, out);
}

void Session::hostReceive(const Event& event, std::vector<SessionEvent>& out) {
    Remote* found = findRemote(event.peer);
    if (found == nullptr) return;
    Remote& remote = *found;
    MessageReader reader(event.data.data(), event.data.size());
    if (!reader.valid()) return hostViolation(remote, out);

    const MessageType type = static_cast<MessageType>(reader.type());
    const bool control = event.channel == Channel::Control;
    if (type == MessageType::Hello && control && !remote.greeted) {
        hostHello(remote, reader, out);
    } else if (type == MessageType::Leave && control && remote.greeted) {
        if (!reader.atEnd()) return hostViolation(remote, out);
        hostRemove(remote, ReasonCode::Left, true, out);
    } else if (type == MessageType::Ping && control && remote.greeted) {
        if (!reader.atEnd()) return hostViolation(remote, out);
    } else if (type == MessageType::Application && remote.greeted) {
        reader.u8();  // the sender the guest wrote: ignored, the host knows who it is
        std::vector<uint8_t> payload = reader.rest();
        if (!reader.valid()) return hostViolation(remote, out);
        SessionEvent received;
        received.type = SessionEventType::Received;
        received.playerId = remote.playerId;
        received.channel = event.channel;
        received.data = std::move(payload);
        out.push_back(std::move(received));
    } else {
        hostViolation(remote, out);
    }
}

void Session::hostRefuse(Remote& remote, ReasonCode reason, const std::string& text) {
    MessageWriter writer(static_cast<uint8_t>(MessageType::Refuse));
    writer.u8(static_cast<uint8_t>(reason));
    writer.string(text.substr(0, kMaxStringLength));
    sendMessage(remote.peer, Channel::Control, writer.finish(), true);
    // the peer is closed after the Refuse has gone out; it is not a player and never was
    transport_->disconnect(remote.peer, static_cast<uint32_t>(reason));
    const PeerId peer = remote.peer;
    remotes_.erase(std::remove_if(remotes_.begin(), remotes_.end(), [peer](const Remote& r) { return r.peer == peer; }),
                   remotes_.end());
}

void Session::hostHello(Remote& remote, MessageReader& reader, std::vector<SessionEvent>& out) {
    const uint16_t version = reader.u16();
    if (!reader.valid()) return hostViolation(remote, out);
    if (version != identity_.protocolVersion) {
        // said before the rest of Hello is read: a newer guest's Hello may have more fields
        return hostRefuse(remote, ReasonCode::ProtocolVersion,
                          "the host speaks protocol " + std::to_string(identity_.protocolVersion) + " and you speak " +
                              std::to_string(version));
    }
    const uint64_t buildId = reader.u64();
    Fingerprint fingerprint{};
    reader.bytes(fingerprint.data(), fingerprint.size());
    const std::string name = reader.string(kMaxPlayerNameLength);
    const uint64_t token = reader.u64();
    if (!reader.valid() || !reader.atEnd() || !playerNameIsValid(name)) return hostViolation(remote, out);

    if (fingerprint != identity_.dataFingerprint) {
        return hostRefuse(remote, ReasonCode::DataFingerprint,
                          "the game data is not the same as the host's (its fingerprint starts " +
                              fingerprintStart(identity_.dataFingerprint) + ", yours " + fingerprintStart(fingerprint) +
                              ")");
    }
    if (identity_.requireSameBuild && buildId != identity_.buildId) {
        return hostRefuse(remote, ReasonCode::BuildMismatch,
                          "the host runs build " + std::to_string(identity_.buildId) + " and you run build " +
                              std::to_string(buildId));
    }
    // The same run's token as a player still in: that player came back over a new link and the old one is dead (its timeout
    // would only end it seconds later): the old one leaves first, so the player has one place, not two
    const PeerId joining = remote.peer;
    if (token != 0) {
        for (size_t index = 0; index < remotes_.size();) {
            Remote& other = remotes_[index];
            if (other.greeted && other.token == token && other.peer != joining) {
                hostRemove(other, ReasonCode::ConnectionLost, true, out);
                index = 0;
            } else {
                ++index;
            }
        }
    }
    return hostWelcome(*findRemote(joining), name, token, out);
}

void Session::hostWelcome(Remote& remote, const std::string& name, uint64_t token, std::vector<SessionEvent>& out) {
    const uint8_t playerId = freePlayerId();
    if (greetedCount() + 1 >= identity_.maxPlayers || playerId == kNoPlayer) {
        return hostRefuse(remote, ReasonCode::SessionFull,
                          "the session is full (" + std::to_string(identity_.maxPlayers) + " players)");
    }

    remote.greeted = true;
    remote.token = token;
    remote.playerId = playerId;
    remote.name = name.empty() ? "Player" + std::to_string(playerId + 1) : name;  // (the tags' PlayerN, coop.md 12.25)

    // the guest first: its id and everyone in, itself included
    const std::vector<PlayerInfo> everyone = players();
    MessageWriter welcome(static_cast<uint8_t>(MessageType::Welcome));
    welcome.u8(playerId);
    welcome.u8(static_cast<uint8_t>(everyone.size()));
    for (const PlayerInfo& info : everyone) {
        welcome.u8(info.id);
        welcome.string(info.name);
    }
    sendMessage(remote.peer, Channel::Control, welcome.finish(), true);

    // then the guests already in
    MessageWriter joined(static_cast<uint8_t>(MessageType::PlayerJoined));
    joined.u8(playerId);
    joined.string(remote.name);
    const std::vector<uint8_t> notice = joined.finish();
    for (const Remote& other : remotes_) {
        if (other.greeted && other.peer != remote.peer) sendMessage(other.peer, Channel::Control, notice, true);
    }

    SessionEvent event;
    event.type = SessionEventType::PlayerJoined;
    event.playerId = playerId;
    event.text = remote.name;
    out.push_back(std::move(event));
}

void Session::hostRemove(Remote& remote, ReasonCode reason, bool closeConnection, std::vector<SessionEvent>& out) {
    const PeerId peer = remote.peer;
    const bool greeted = remote.greeted;
    const uint8_t playerId = remote.playerId;
    const std::string name = remote.name;
    if (closeConnection) transport_->disconnect(peer, static_cast<uint32_t>(reason));
    remotes_.erase(std::remove_if(remotes_.begin(), remotes_.end(), [peer](const Remote& r) { return r.peer == peer; }),
                   remotes_.end());
    if (!greeted) return;

    MessageWriter writer(static_cast<uint8_t>(MessageType::PlayerLeft));
    writer.u8(playerId);
    writer.u8(static_cast<uint8_t>(reason));
    const std::vector<uint8_t> notice = writer.finish();
    for (const Remote& other : remotes_) {
        if (other.greeted) sendMessage(other.peer, Channel::Control, notice, true);
    }
    SessionEvent event;
    event.type = SessionEventType::PlayerLeft;
    event.playerId = playerId;
    event.reason = reason;
    event.text = name;
    out.push_back(std::move(event));
}

void Session::hostCheckTimeouts(std::vector<SessionEvent>& out) {
    // a guest not heard from for the silence limit (the lobby's): its link is dead
    if (silenceLimitMilliseconds_ != 0) {
        for (size_t index = 0; index < remotes_.size();) {
            Remote& remote = remotes_[index];
            if (remote.greeted && nowMilliseconds_ - remote.heardMilliseconds > silenceLimitMilliseconds_) {
                hostRemove(remote, ReasonCode::ConnectionLost, true, out);
            } else {
                ++index;
            }
        }
    }


    // a peer that connected and never said Hello
    for (size_t index = 0; index < remotes_.size();) {
        const Remote& remote = remotes_[index];
        if (!remote.greeted && nowMilliseconds_ - remote.connectedAtMilliseconds > kHandshakeTimeoutMilliseconds) {
            transport_->disconnect(remote.peer, static_cast<uint32_t>(ReasonCode::Timeout));
            remotes_.erase(remotes_.begin() + static_cast<std::ptrdiff_t>(index));
        } else {
            ++index;
        }
    }
}

}  // namespace Host::Network
