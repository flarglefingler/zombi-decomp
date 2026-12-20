#include <chrono>
#include <cstdio>
#include <functional>
#include <thread>

#include "Network/CoopSession.h"
#include "Network/EnetTransport.h"
#include "Network/Message.h"
#include "Tools/Net/NetCheckSupport.h"
#include "Tools/Net/NetChecks.h"

namespace Host::Tools::Net {

using namespace Host::Network;

// ---------------------------------------------------------------------------------------------------------------
// The rig

SessionIdentity SessionRig::identity(const char* name) {
    SessionIdentity identity;
    // The rig simulates separate processes. Sharing the process default token would replace the previous guest.
    static uint64_t nextToken = 1000;
    identity.token = ++nextToken;
    identity.buildId = 100;
    identity.dataFingerprint.fill(7);
    identity.playerName = name;
    return identity;
}

Member& SessionRig::add(const SessionIdentity& identity) {
    auto member = std::make_unique<Member>();
    member->session = std::make_unique<Session>(std::make_unique<LoopbackTransport>(network), identity);
    members_.push_back(std::move(member));
    return *members_.back();
}

Member& SessionRig::startHost(const SessionIdentity& identity, uint16_t port) {
    Member& member = add(identity);
    std::string error;
    member.session->host(port, &error);
    return member;
}

Member& SessionRig::startGuest(const SessionIdentity& identity, uint16_t port) {
    Member& member = add(identity);
    std::string error;
    member.session->join({LoopbackTransport::kHostName, port}, &error);
    return member;
}

void SessionRig::pump(int rounds) {
    for (int round = 0; round < rounds; ++round) {
        nowMilliseconds += 10;
        for (auto& member : members_) member->session->update(nowMilliseconds, member->events);
    }
}

namespace {

constexpr uint16_t kPort = 5000;

bool contains(const std::string& text, const std::string& part) { return text.find(part) != std::string::npos; }

const std::vector<uint8_t> kPayload = {1, 2, 3};

bool sameBytes(const SessionEvent* event, const std::vector<uint8_t>& bytes) {
    return event != nullptr && event->data == bytes;
}

// A raw peer for what a session must survive: it speaks to the transport directly
struct RawPeer {
    LoopbackTransport transport;
    PeerId peer = kInvalidPeer;
    explicit RawPeer(LoopbackNetwork& network) : transport(network) {}
    bool connect(uint16_t port) {
        return (peer = transport.connect({LoopbackTransport::kHostName, port}, nullptr)) != kInvalidPeer;
    }
    void send(const std::vector<uint8_t>& packet, Channel channel = Channel::Control) {
        transport.send(peer, channel, packet.data(), packet.size(), true);
    }
    std::vector<Event> poll() {
        std::vector<Event> events;
        transport.poll(events);
        return events;
    }
};

std::vector<uint8_t> helloPacket(uint16_t version, uint64_t build, uint8_t fingerprint, const std::string& name) {
    MessageWriter hello(static_cast<uint8_t>(MessageType::Hello));
    hello.u16(version);
    hello.u64(build);
    const std::vector<uint8_t> bytes(kFingerprintSize, fingerprint);
    hello.bytes(bytes.data(), bytes.size());
    hello.string(name);
    static uint64_t token = 0;
    hello.u64(++token);  // a run's token: each packet made here is another run's
    return hello.finish();
}

}  // namespace

// ---------------------------------------------------------------------------------------------------------------
// The handshake

void checkHandshake(Checker& checker) {
    // joining, the other guests' notices, the full session
    {
        SessionRig rig;
        Member& host = rig.startHost(SessionRig::identity("Sam"), kPort);
        Member& ann = rig.startGuest(SessionRig::identity("Ann"), kPort);
        rig.pump();
        const SessionEvent* accepted = ann.first(SessionEventType::JoinAccepted);
        checker.check(accepted != nullptr && accepted->playerId == 1 && accepted->players.size() == 2 &&
                          ann.session->state() == SessionState::Joined && ann.session->localPlayerId() == 1,
                      "handshake_accepts_a_guest_as_player_1");
        checker.check(host.session->localPlayerId() == kHostPlayerId && host.session->isHost() &&
                          host.count(SessionEventType::PlayerJoined) == 1 &&
                          host.first(SessionEventType::PlayerJoined)->playerId == 1 &&
                          host.first(SessionEventType::PlayerJoined)->text == "Ann" &&
                          host.session->players().size() == 2,
                      "handshake_host_is_player_0_and_sees_the_guest");

        Member& bob = rig.startGuest(SessionRig::identity("Bob"), kPort);
        Member& cy = rig.startGuest(SessionRig::identity("Cy"), kPort);
        rig.pump();
        checker.check(bob.first(SessionEventType::JoinAccepted)->playerId == 2 &&
                          cy.first(SessionEventType::JoinAccepted)->playerId == 3 &&
                          cy.first(SessionEventType::JoinAccepted)->players.size() == 4,
                      "handshake_ids_go_to_the_lowest_free_number");
        checker.check(ann.count(SessionEventType::PlayerJoined) == 2 && ann.session->players().size() == 4 &&
                          ann.session->players()[2].name == "Bob",
                      "handshake_the_others_are_told_who_joined");

        Member& dee = rig.startGuest(SessionRig::identity("Dee"), kPort);
        rig.pump();
        const SessionEvent* refused = dee.first(SessionEventType::JoinRefused);
        checker.check(refused != nullptr && refused->reason == ReasonCode::SessionFull && !refused->text.empty() &&
                          dee.session->state() == SessionState::Ended && host.session->players().size() == 4 &&
                          host.count(SessionEventType::PlayerJoined) == 3,
                      "handshake_refuses_a_fifth_player_with_a_reason", refused ? refused->text : "");

        // the game's own bytes
        ann.session->send(kHostPlayerId, Channel::Events, kPayload.data(), kPayload.size(), true);
        rig.pump();
        const SessionEvent* heard = host.last(SessionEventType::Received);
        checker.check(sameBytes(heard, kPayload) && heard->playerId == 1 && heard->channel == Channel::Events,
                      "session_carries_a_guests_bytes_to_the_host_as_that_player");
        host.session->send(2, Channel::State, kPayload.data(), kPayload.size(), false);
        rig.pump();
        checker.check(sameBytes(bob.last(SessionEventType::Received), kPayload) &&
                          bob.last(SessionEventType::Received)->playerId == kHostPlayerId &&
                          bob.last(SessionEventType::Received)->channel == Channel::State &&
                          ann.count(SessionEventType::Received) == 0,
                      "session_carries_the_hosts_bytes_to_one_guest");
        host.session->sendToAll(Channel::Events, kPayload.data(), kPayload.size(), true);
        rig.pump();
        checker.check(ann.count(SessionEventType::Received) == 1 && bob.count(SessionEventType::Received) == 2 &&
                          cy.count(SessionEventType::Received) == 1,
                      "session_send_to_all_reaches_every_guest");
        checker.check(!ann.session->send(2, Channel::Events, kPayload.data(), kPayload.size(), true) &&
                          !host.session->send(9, Channel::Events, kPayload.data(), kPayload.size(), true),
                      "session_refuses_a_guest_to_guest_send_and_an_unknown_player");
        PeerStatistics statistics;
        checker.check(host.session->playerStatistics(1, statistics) && statistics.packetsSent > 0 &&
                          statistics.bytesReceived > 0 && !host.session->playerStatistics(9, statistics),
                      "session_reports_statistics_per_player");

        // a guest leaves politely, another vanishes, a new one takes the free number
        const size_t before = ann.events.size();
        bob.session->leave();
        rig.pump();
        const SessionEvent* left = host.last(SessionEventType::PlayerLeft);
        checker.check(left != nullptr && left->playerId == 2 && left->reason == ReasonCode::Left &&
                          left->text == "Bob" && host.session->players().size() == 3 && ann.events.size() > before &&
                          ann.last(SessionEventType::PlayerLeft)->playerId == 2 && ann.session->players().size() == 3 &&
                          bob.session->state() == SessionState::Ended,
                      "session_leave_is_told_to_everyone");
        cy.session->transport().shutdown();
        rig.pump();
        checker.check(host.last(SessionEventType::PlayerLeft)->playerId == 3 &&
                          host.last(SessionEventType::PlayerLeft)->reason == ReasonCode::ConnectionLost &&
                          host.session->players().size() == 2,
                      "session_a_lost_connection_is_a_player_left");
        Member& eve = rig.startGuest(SessionRig::identity("Eve"), kPort);
        rig.pump();
        checker.check(eve.first(SessionEventType::JoinAccepted) != nullptr &&
                          eve.first(SessionEventType::JoinAccepted)->playerId == 2,
                      "session_a_freed_id_is_given_again");

        // a guest that left joins again with the same session object
        std::string error;
        checker.check(bob.session->join({LoopbackTransport::kHostName, kPort}, &error), "session_rejoin_starts");
        rig.pump();
        checker.check(bob.session->state() == SessionState::Joined && bob.session->localPlayerId() == 3 &&
                          host.session->players().size() == 4,
                      "session_a_guest_can_join_again_after_leaving");

        // the host ends it
        host.session->leave();
        rig.pump();
        checker.check(ann.count(SessionEventType::HostQuit) == 1 && eve.count(SessionEventType::HostQuit) == 1 &&
                          bob.count(SessionEventType::HostQuit) == 1 && ann.session->state() == SessionState::Ended &&
                          host.session->state() == SessionState::Ended,
                      "session_the_host_quitting_ends_it_for_everyone");
    }

    // the refusals
    {
        SessionRig rig;
        Member& host = rig.startHost(SessionRig::identity("Sam"), kPort);
        SessionIdentity oldProtocol = SessionRig::identity("Old");
        oldProtocol.protocolVersion = 99;
        Member& old = rig.startGuest(oldProtocol, kPort);
        rig.pump();
        const SessionEvent* refused = old.first(SessionEventType::JoinRefused);
        checker.check(refused != nullptr && refused->reason == ReasonCode::ProtocolVersion &&
                          contains(refused->text, "protocol " + std::to_string(kProtocolVersion)) &&
                          contains(refused->text, "99") && host.session->players().size() == 1 &&
                          host.count(SessionEventType::PlayerJoined) == 0,
                      "refuses_a_wrong_protocol_version", refused ? refused->text : "");

        SessionIdentity otherData = SessionRig::identity("Data");
        otherData.dataFingerprint.fill(8);
        Member& data = rig.startGuest(otherData, kPort);
        rig.pump();
        refused = data.first(SessionEventType::JoinRefused);
        checker.check(refused != nullptr && refused->reason == ReasonCode::DataFingerprint &&
                          contains(refused->text, "07070707") && contains(refused->text, "08080808") &&
                          host.session->players().size() == 1,
                      "refuses_a_wrong_data_fingerprint", refused ? refused->text : "");

        SessionIdentity otherBuild = SessionRig::identity("Build");
        otherBuild.buildId = 101;
        Member& build = rig.startGuest(otherBuild, kPort);
        rig.pump();
        refused = build.first(SessionEventType::JoinRefused);
        checker.check(refused != nullptr && refused->reason == ReasonCode::BuildMismatch &&
                          contains(refused->text, "101"),
                      "refuses_a_wrong_build", refused ? refused->text : "");

        // a good guest after three refusals
        Member& good = rig.startGuest(SessionRig::identity("Good"), kPort);
        rig.pump();
        checker.check(good.first(SessionEventType::JoinAccepted) != nullptr && host.session->players().size() == 2,
                      "after_refusals_a_good_guest_still_joins");
    }
    {
        SessionRig rig;
        SessionIdentity lenient = SessionRig::identity("Sam");
        lenient.requireSameBuild = false;
        rig.startHost(lenient, kPort);
        SessionIdentity otherBuild = SessionRig::identity("Build");
        otherBuild.buildId = 101;
        Member& build = rig.startGuest(otherBuild, kPort);
        rig.pump();
        checker.check(build.first(SessionEventType::JoinAccepted) != nullptr,
                      "a_host_that_does_not_require_the_build_accepts_another");
    }
    {
        SessionRig rig;
        SessionIdentity small = SessionRig::identity("Sam");
        small.maxPlayers = 2;
        Member& host = rig.startHost(small, kPort);
        Member& one = rig.startGuest(SessionRig::identity("One"), kPort);
        Member& two = rig.startGuest(SessionRig::identity("Two"), kPort);
        rig.pump();
        checker.check(one.first(SessionEventType::JoinAccepted) != nullptr &&
                          two.first(SessionEventType::JoinRefused) != nullptr &&
                          two.first(SessionEventType::JoinRefused)->reason == ReasonCode::SessionFull &&
                          host.session->players().size() == 2,
                      "a_host_can_limit_the_players_below_four");
    }

    // bad names, silence and garbage
    {
        SessionRig rig;
        Member& host = rig.startHost(SessionRig::identity("Sam"), kPort);
        Member& control = rig.startGuest(SessionRig::identity("Con\ntrol"), kPort);
        Member& longName = rig.startGuest(SessionRig::identity("0123456789012345678901234567890123456789"), kPort);
        rig.pump();
        checker.check(control.first(SessionEventType::JoinAccepted) == nullptr &&
                          longName.first(SessionEventType::JoinAccepted) == nullptr &&
                          host.session->players().size() == 1,
                      "refuses_a_name_with_control_characters_or_too_long");

        RawPeer silent(rig.network);
        silent.connect(kPort);
        rig.pump(10);
        rig.nowMilliseconds += kHandshakeTimeoutMilliseconds + 100;
        rig.pump(3);
        bool dropped = false;
        for (const Event& event : silent.poll())
            dropped = dropped || (event.type == EventType::Disconnected &&
                                  event.reason == static_cast<uint32_t>(ReasonCode::Timeout));
        checker.check(dropped, "a_peer_that_never_says_hello_is_dropped_after_the_timeout");

        RawPeer early(rig.network);
        early.connect(kPort);
        MessageWriter application(static_cast<uint8_t>(MessageType::Application));
        application.u8(0).u8(1);
        early.send(application.finish(), Channel::Events);
        rig.pump();
        bool closed = false;
        for (const Event& event : early.poll()) closed = closed || event.type == EventType::Disconnected;
        checker.check(closed && host.session->players().size() == 1, "a_packet_before_hello_is_a_protocol_violation");

        RawPeer twice(rig.network);
        twice.connect(kPort);
        twice.send(helloPacket(kProtocolVersion, 100, 7, "Twice"));
        twice.send(helloPacket(kProtocolVersion, 100, 7, "Twice"));
        rig.pump();
        checker.check(host.session->players().size() == 1 && host.count(SessionEventType::PlayerJoined) == 1 &&
                          host.last(SessionEventType::PlayerLeft) != nullptr,
                      "a_second_hello_is_a_protocol_violation");

        RawPeer tail(rig.network);
        tail.connect(kPort);
        std::vector<uint8_t> withTail = helloPacket(kProtocolVersion, 100, 7, "Tail");
        withTail.push_back(0);
        withTail[1] += 1;
        tail.send(withTail);
        rig.pump();
        checker.check(host.session->players().size() == 1, "a_hello_with_a_tail_is_refused");
    }

    // a guest whose host never answers, or answers with garbage
    {
        SessionRig rig;
        LoopbackTransport mute(rig.network);
        mute.listen(kPort, 2, nullptr);
        Member& guest = rig.startGuest(SessionRig::identity("Guest"), kPort);
        rig.pump();
        rig.nowMilliseconds += kJoinTimeoutMilliseconds + 100;
        rig.pump(2);
        checker.check(guest.first(SessionEventType::JoinRefused) != nullptr &&
                          guest.first(SessionEventType::JoinRefused)->reason == ReasonCode::Timeout,
                      "a_join_that_is_never_answered_times_out");
    }
    {
        SessionRig rig;
        LoopbackTransport liar(rig.network);
        liar.listen(kPort, 2, nullptr);
        Member& guest = rig.startGuest(SessionRig::identity("Guest"), kPort);
        rig.pump();
        std::vector<Event> events;
        liar.poll(events);
        PeerId peer = kInvalidPeer;
        for (const Event& event : events) {
            if (event.type == EventType::Connected) peer = event.peer;
        }
        const uint8_t garbage[7] = {2, 9, 0, 0, 0, 1, 2};
        liar.send(peer, Channel::Control, garbage, sizeof(garbage), true);
        rig.pump();
        checker.check(guest.first(SessionEventType::JoinRefused) != nullptr &&
                          guest.first(SessionEventType::JoinRefused)->reason == ReasonCode::Malformed,
                      "a_welcome_that_does_not_read_ends_the_join");
    }
}

// ---------------------------------------------------------------------------------------------------------------
// Garbage at a session

void checkSessionFuzz(Checker& checker) {
    Random random(0xBADC0DE);
    // the host: five hundred strangers, each with a few packets of nonsense, some shaped like the real ones
    SessionRig rig;
    Member& host = rig.startHost(SessionRig::identity("Sam"), kPort);
    int packets = 0;
    for (int stranger = 0; stranger < 500; ++stranger) {
        RawPeer peer(rig.network);
        if (!peer.connect(kPort)) {
            rig.pump(2);
            --stranger;
            continue;
        }
        const int count = 1 + static_cast<int>(random.next() % 4);
        for (int index = 0; index < count; ++index) {
            std::vector<uint8_t> packet;
            const uint64_t shape = random.next() % 4;
            if (shape == 0) {
                packet.resize(random.next() % 80);
                for (uint8_t& byte : packet) byte = static_cast<uint8_t>(random.next());
            } else if (shape == 3) {
                // a real Hello with a few bytes changed (the header's length stays right): the refusals, at scale
                packet = helloPacket(kProtocolVersion, 100, 7, "Fuzz");
                const size_t changes = random.next() % 3;
                for (size_t change = 0; change < changes; ++change) {
                    const size_t position = kMessageHeaderSize + random.next() % (packet.size() - kMessageHeaderSize);
                    packet[position] = static_cast<uint8_t>(random.next());
                }
            } else {
                MessageWriter writer(static_cast<uint8_t>(random.next() % 10));
                const size_t fields = random.next() % 60;
                for (size_t field = 0; field < fields; ++field) writer.u8(static_cast<uint8_t>(random.next()));
                packet = writer.finish();
                if (shape == 2 && packet.size() > 8)
                    packet[5] = uint8_t(kProtocolVersion);  // the protocol's version in a Hello-shaped packet
            }
            peer.transport.send(peer.peer, static_cast<Channel>(random.next() % kChannelCount), packet.data(),
                                packet.size(), random.next() % 2 == 0);
            ++packets;
        }
        rig.pump(2);
    }
    rig.pump(4);
    Member& after = rig.startGuest(SessionRig::identity("After"), kPort);
    rig.pump();
    char detail[100];
    std::snprintf(detail, sizeof(detail), "packets=%d joined_by_chance=%d", packets,
                  host.count(SessionEventType::PlayerJoined) - 1);
    checker.check(host.session->state() == SessionState::Hosting &&
                      after.first(SessionEventType::JoinAccepted) != nullptr,
                  "fuzz_the_host_survives_garbage_and_still_takes_a_good_guest", detail);

    // the guest: three hundred hosts that answer with nonsense
    int ended = 0;
    int joined = 0;
    for (int round = 0; round < 300; ++round) {
        SessionRig lone;
        LoopbackTransport liar(lone.network);
        liar.listen(kPort, 2, nullptr);
        Member& guest = lone.startGuest(SessionRig::identity("Guest"), kPort);
        lone.pump(3);
        std::vector<Event> events;
        liar.poll(events);
        PeerId peer = kInvalidPeer;
        for (const Event& event : events) {
            if (event.type == EventType::Connected) peer = event.peer;
        }
        std::vector<uint8_t> packet;
        const uint64_t shape = random.next() % 3;
        if (shape == 0) {
            packet.resize(random.next() % 60);
            for (uint8_t& byte : packet) byte = static_cast<uint8_t>(random.next());
        } else if (shape == 1) {
            // a real Welcome with a few bytes changed
            MessageWriter welcome(static_cast<uint8_t>(MessageType::Welcome));
            welcome.u8(1).u8(2).u8(0).string("Host").u8(1).string("Guest");
            packet = welcome.finish();
            const size_t changes = random.next() % 3;
            for (size_t change = 0; change < changes; ++change) {
                const size_t position = kMessageHeaderSize + random.next() % (packet.size() - kMessageHeaderSize);
                packet[position] = static_cast<uint8_t>(random.next() % 8);
            }
        } else {
            MessageWriter writer(static_cast<uint8_t>(1 + random.next() % 8));
            const size_t fields = random.next() % 40;
            for (size_t field = 0; field < fields; ++field) writer.u8(static_cast<uint8_t>(random.next() % 6));
            packet = writer.finish();
        }
        liar.send(peer, static_cast<Channel>(random.next() % kChannelCount), packet.data(), packet.size(), true);
        lone.pump(3);
        // whatever it did, the guest is in a state it can name, and a Welcome it believed is a real list
        const SessionState state = guest.session->state();
        const bool coherent = state == SessionState::Joining || state == SessionState::Ended ||
                              (state == SessionState::Joined && guest.session->localPlayerId() != kHostPlayerId &&
                               guest.session->localPlayerId() < kMaxPlayers && !guest.session->players().empty());
        if (!coherent) {
            checker.check(false, "fuzz_the_guest_survives_garbage_from_a_host", "round " + std::to_string(round));
            return;
        }
        ended += state == SessionState::Ended ? 1 : 0;
        joined += state == SessionState::Joined ? 1 : 0;
    }
    checker.check(true, "fuzz_the_guest_survives_garbage_from_a_host",
                  "ended=" + std::to_string(ended) + " joined=" + std::to_string(joined) + " of 300");
}

// ---------------------------------------------------------------------------------------------------------------
// The same session over real UDP on this machine

namespace {

// Real time for ENet: updates the sessions until `done` is true or `timeoutMilliseconds` pass
bool pumpUntil(const std::function<bool()>& done, std::vector<Member*> members, int timeoutMilliseconds) {
    const auto start = std::chrono::steady_clock::now();
    while (true) {
        const auto elapsed = std::chrono::steady_clock::now() - start;
        const uint64_t now =
            static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count());
        for (Member* member : members) member->session->update(now, member->events);
        if (done()) return true;
        if (now > static_cast<uint64_t>(timeoutMilliseconds)) return false;
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

Member makeEnetMember(const SessionIdentity& identity) {
    Member member;
    member.session = std::make_unique<Session>(std::make_unique<EnetTransport>(), identity);
    return member;
}

void checkCoopRoster(Checker& checker) {
    CoopOptions options;
    options.host = true;
    options.playerName = "Host";
    options.package.resize(32001, 42);  // two full chunks and a final byte
    std::string error;
    auto host = CoopSession::start(options, &error);
    if (!host) {
        checker.check(false, "coop_roster_host", error);
        return;
    }

    const auto package = std::move(options.package);
    options.host = false;
    options.address = "127.0.0.1";
    options.port = host->listeningPort();
    options.playerName = "Ann";
    options.reconnectToken = 1;
    auto ann = CoopSession::start(options, &error);
    options.playerName = "Bob";
    options.reconnectToken = 2;
    auto bob = CoopSession::start(options, &error);
    if (!ann || !bob) {
        checker.check(false, "coop_roster_guests", error);
        return;
    }

    auto wait = [&](auto done) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        do {
            host->update(2);
            ann->update(2);
            if (bob) bob->update(2);
            if (done()) return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        } while (std::chrono::steady_clock::now() < deadline);
        return false;
    };

    coop::Peer peer;
    const bool joined = wait([&] {
        return host->peerCount() == 2 && ann->peerCount() == 2 && bob->peerCount() == 2 && ann->packageReady() &&
               bob->packageReady();
    });
    checker.check(joined && ann->peer(0, peer) && peer.isHost && ann->peer(1, peer) && peer.name == "Bob" &&
                      !ann->peer(2, peer) && !ann->peer(-1, peer),
                  "coop_roster_excludes_self");
    checker.check(ann->package() == package && bob->package() == package, "coop_join_package_chunk_order");

    const auto revision = host->rosterRevision();
    const uint8_t event[] = {1, 2};
    ann->send(kHostPlayerId, coop::Channel::Events, event, sizeof event, true);
    coop::Message received;
    checker.check(wait([&] { return host->poll(received); }) && received.from == ann->localPlayerId() &&
                      host->rosterRevision() == revision,
                  "coop_payload_keeps_roster");

    bob.reset();
    checker.check(wait([&] { return host->peerCount() == 1 && ann->peerCount() == 1; }) && host->peer(0, peer) &&
                      peer.name == "Ann" && host->rosterRevision() != revision,
                  "coop_roster_after_leave");
}

}  // namespace

void checkEnet(Checker& checker) {
    checkCoopRoster(checker);
    Member host = makeEnetMember(SessionRig::identity("Sam"));
    Member guest = makeEnetMember(SessionRig::identity("Ann"));
    std::string error;
    if (!host.session->host(0, &error)) {
        checker.check(false, "enet_host_listens", error);
        return;
    }
    const uint16_t port = host.session->transport().listeningPort();
    checker.check(port != 0, "enet_host_listens", "port=" + std::to_string(port));
    guest.session->join({"127.0.0.1", port}, &error);
    const bool joined =
        pumpUntil([&] { return guest.count(SessionEventType::JoinAccepted) == 1; }, {&host, &guest}, 5000);
    checker.check(joined && guest.session->localPlayerId() == 1 && host.session->players().size() == 2,
                  "enet_handshake_over_real_udp");

    // 100 reliable events and 100 unreliable states each way
    for (int index = 0; index < 100; ++index) {
        const std::vector<uint8_t> event = {static_cast<uint8_t>(index)};
        guest.session->send(kHostPlayerId, Channel::Events, event.data(), event.size(), true);
        host.session->send(1, Channel::Events, event.data(), event.size(), true);
        guest.session->send(kHostPlayerId, Channel::State, event.data(), event.size(), false);
        host.session->send(1, Channel::State, event.data(), event.size(), false);
        if (index % 10 == 9) {
            host.session->update(host.session->currentTimeMilliseconds(), host.events);
            guest.session->update(guest.session->currentTimeMilliseconds(), guest.events);
        }
    }
    auto reliableCount = [](const Member& member) {
        int total = 0;
        for (const SessionEvent& event : member.events)
            total += event.type == SessionEventType::Received && event.channel == Channel::Events;
        return total;
    };
    pumpUntil([&] { return reliableCount(host) == 100 && reliableCount(guest) == 100; }, {&host, &guest}, 5000);
    auto inOrder = [](const Member& member) {
        int expected = 0;
        for (const SessionEvent& event : member.events) {
            if (event.type != SessionEventType::Received || event.channel != Channel::Events) continue;
            if (event.data.size() != 1 || event.data[0] != expected++) return false;
        }
        return true;
    };
    checker.check(reliableCount(host) == 100 && reliableCount(guest) == 100 && inOrder(host) && inOrder(guest),
                  "enet_reliable_events_arrive_in_order_both_ways");
    PeerStatistics statistics;
    const bool haveStatistics = guest.session->playerStatistics(kHostPlayerId, statistics);
    checker.check(haveStatistics && statistics.packetsSent >= 200 && statistics.packetsReceived >= 100 &&
                      statistics.bytesSent > 0,
                  "enet_statistics_count_packets", "rtt_ms=" + std::to_string(statistics.roundTripMilliseconds));

    // refused by version over the wire, then the polite leave, then the same guest back in
    SessionIdentity old = SessionRig::identity("Old");
    old.protocolVersion = 9;
    Member stranger = makeEnetMember(old);
    stranger.session->join({"127.0.0.1", port}, &error);
    pumpUntil([&] { return stranger.count(SessionEventType::JoinRefused) == 1; }, {&host, &guest, &stranger}, 5000);
    checker.check(stranger.first(SessionEventType::JoinRefused) != nullptr &&
                      stranger.first(SessionEventType::JoinRefused)->reason == ReasonCode::ProtocolVersion &&
                      host.session->players().size() == 2,
                  "enet_refusal_reaches_the_guest_over_real_udp");
    guest.session->leave();
    pumpUntil([&] { return host.count(SessionEventType::PlayerLeft) == 1; }, {&host, &guest}, 5000);
    checker.check(host.count(SessionEventType::PlayerLeft) == 1 &&
                      host.last(SessionEventType::PlayerLeft)->reason == ReasonCode::Left &&
                      host.session->players().size() == 1,
                  "enet_leave_reaches_the_host");
    guest.events.clear();
    guest.session->join({"127.0.0.1", port}, &error);
    pumpUntil([&] { return guest.count(SessionEventType::JoinAccepted) == 1; }, {&host, &guest}, 5000);
    checker.check(guest.first(SessionEventType::JoinAccepted) != nullptr && host.session->players().size() == 2,
                  "enet_reconnect_after_leaving");

    // the host ends it
    host.session->leave();
    pumpUntil([&] { return guest.count(SessionEventType::HostQuit) == 1; }, {&host, &guest}, 5000);
    checker.check(guest.count(SessionEventType::HostQuit) == 1, "enet_host_quit_reaches_the_guest");
}

}  // namespace Host::Tools::Net
