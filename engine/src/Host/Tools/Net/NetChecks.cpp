#include "Tools/Net/NetChecks.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <set>
#include <thread>

#include "Network/FakeDiscovery.h"
#include "Network/LoopbackTransport.h"
#include "Network/Message.h"
#include "Network/SimulatedLink.h"
#include "Tools/Net/NetCheckSupport.h"

#if defined(__APPLE__)
#include "Network/MacOS/BonjourDiscovery.h"
#endif

namespace Host::Tools::Net {

using namespace Host::Network;

void Checker::check(bool ok, const std::string& name, const std::string& detail) {
    ok ? ++passed : ++failed;
    std::printf("NET-CHECK name=%s result=%s%s%s\n", name.c_str(), ok ? "ok" : "FAIL",
                detail.empty() ? "" : " detail=", detail.c_str());
    std::fflush(stdout);
}

// ---------------------------------------------------------------------------------------------------------------
// The framing

namespace {

std::vector<uint8_t> withLength(std::vector<uint8_t> packet, uint32_t length) {
    for (int index = 0; index < 4; ++index) packet[1 + index] = static_cast<uint8_t>(length >> (8 * index));
    return packet;
}

}  // namespace

void checkFraming(Checker& checker) {
    // a round trip of every field type, and the bytes of the header
    MessageWriter writer(static_cast<uint8_t>(MessageType::Hello));
    writer.u8(0xAB).u16(0xBEEF).u32(0xDEADBEEF).u64(0x0123456789ABCDEFull).string("Sam");
    const uint8_t blob[3] = {1, 2, 3};
    writer.bytes(blob, 3);
    const std::vector<uint8_t> packet = writer.finish();
    checker.check(packet.size() == kMessageHeaderSize + 1 + 2 + 4 + 8 + 4 + 3, "framing_size");
    checker.check(packet[0] == 1 && packet[1] == packet.size() - kMessageHeaderSize && packet[2] == 0 &&
                      packet[3] == 0 && packet[4] == 0,
                  "framing_header_little_endian");
    MessageReader reader(packet.data(), packet.size());
    const uint8_t a = reader.u8();
    const uint16_t b = reader.u16();
    const uint32_t c = reader.u32();
    const uint64_t d = reader.u64();
    const std::string e = reader.string(31);
    uint8_t out[3] = {};
    const bool got = reader.bytes(out, 3);
    checker.check(reader.valid() && reader.type() == 1 && a == 0xAB && b == 0xBEEF && c == 0xDEADBEEF &&
                      d == 0x0123456789ABCDEFull && e == "Sam" && got && out[2] == 3 && reader.atEnd(),
                  "framing_round_trip");

    // what a reader refuses
    MessageReader empty(nullptr, 0);
    checker.check(!empty.valid(), "framing_refuses_empty");
    MessageReader shortHeader(packet.data(), 4);
    checker.check(!shortHeader.valid(), "framing_refuses_short_header");
    const std::vector<uint8_t> longer =
        withLength(packet, static_cast<uint32_t>(packet.size() - kMessageHeaderSize + 1));
    checker.check(!MessageReader(longer.data(), longer.size()).valid(), "framing_refuses_length_too_large");
    const std::vector<uint8_t> shorter =
        withLength(packet, static_cast<uint32_t>(packet.size() - kMessageHeaderSize - 1));
    checker.check(!MessageReader(shorter.data(), shorter.size()).valid(), "framing_refuses_length_too_small");
    const std::vector<uint8_t> huge = withLength(packet, 0xFFFFFFFFu);
    checker.check(!MessageReader(huge.data(), huge.size()).valid(), "framing_refuses_huge_length");
    MessageReader overrun(packet.data(), packet.size());
    overrun.u64();
    overrun.u64();
    overrun.u64();
    checker.check(!overrun.valid() && overrun.u8() == 0 && overrun.remaining() == 0,
                  "framing_refuses_reading_past_end");
    MessageReader tail(packet.data(), packet.size());
    tail.u8();
    checker.check(tail.valid() && !tail.atEnd(), "framing_sees_an_unread_tail");
    MessageReader longString(packet.data(), packet.size());
    longString.u8();
    longString.u16();
    longString.u32();
    longString.u64();
    longString.string(2);  // "Sam" is 3 bytes: over this reader's limit
    checker.check(!longString.valid(), "framing_refuses_string_over_limit");

    // what a writer refuses
    MessageWriter fits(2);
    fits.string(std::string(kMaxStringLength, 'x'));
    checker.check(fits.ok() && !fits.finish().empty(), "framing_writes_the_longest_string");
    MessageWriter overflowString(2);
    overflowString.string(std::string(kMaxStringLength + 1, 'x'));
    checker.check(!overflowString.ok() && overflowString.finish().empty(), "framing_refuses_a_string_that_is_too_long");
    MessageWriter overflowPayload(2);
    const std::vector<uint8_t> megabyte(kMaxMessagePayload, 0);
    overflowPayload.bytes(megabyte.data(), megabyte.size());
    const bool atLimit = overflowPayload.ok();
    overflowPayload.u8(1);
    checker.check(atLimit && !overflowPayload.ok() && overflowPayload.finish().empty(),
                  "framing_refuses_a_payload_over_the_limit");

    // garbage: random packets, some with a correct header, read as every field in turn; nothing may crash, and a
    // reader that says valid() must have stayed inside its packet
    Random random(0xF00D);
    int accepted = 0;
    bool stayed = true;
    for (int round = 0; round < 20000; ++round) {
        std::vector<uint8_t> garbage(random.next() % 70);
        for (uint8_t& byte : garbage) byte = static_cast<uint8_t>(random.next());
        if (garbage.size() >= kMessageHeaderSize && random.next() % 2 == 0) {
            garbage = withLength(garbage, static_cast<uint32_t>(garbage.size() - kMessageHeaderSize));
        }
        MessageReader fuzz(garbage.data(), garbage.size());
        fuzz.u8();
        fuzz.u16();
        fuzz.string(31);
        fuzz.u64();
        std::vector<uint8_t> rest = fuzz.rest();
        if (fuzz.valid()) {
            ++accepted;
            stayed = stayed && rest.size() + kMessageHeaderSize <= garbage.size();
        }
    }
    checker.check(stayed && accepted > 0 && accepted < 20000, "framing_fuzz_20000_packets",
                  "accepted=" + std::to_string(accepted));
}

// ---------------------------------------------------------------------------------------------------------------
// The loopback transport

void checkLoopback(Checker& checker) {
    LoopbackNetwork network;
    LoopbackTransport host(network);
    LoopbackTransport guest(network);
    std::string error;
    checker.check(host.listen(0, 2, &error) && host.listeningPort() != 0, "loopback_listen_picks_a_port");
    LoopbackTransport other(network);
    checker.check(!other.listen(host.listeningPort(), 1, &error) && !error.empty(), "loopback_refuses_a_port_in_use");
    checker.check(guest.connect({"loopback", 9}, &error) == kInvalidPeer, "loopback_refuses_nothing_listening");

    const PeerId toHost = guest.connect({"loopback", host.listeningPort()}, &error);
    std::vector<Event> hostEvents;
    std::vector<Event> guestEvents;
    host.poll(hostEvents);
    guest.poll(guestEvents);
    checker.check(toHost != kInvalidPeer && hostEvents.size() == 1 && hostEvents[0].type == EventType::Connected &&
                      guestEvents.size() == 1 && guestEvents[0].type == EventType::Connected,
                  "loopback_connect_raises_connected_on_both_ends");
    const PeerId toGuest = hostEvents[0].peer;

    // packets keep their order and their channel
    const uint8_t first[2] = {1, 2};
    const uint8_t second[1] = {3};
    guest.send(toHost, Channel::Events, first, 2, true);
    guest.send(toHost, Channel::State, second, 1, false);
    guest.send(toHost, Channel::Events, second, 1, true);
    hostEvents.clear();
    host.poll(hostEvents);
    checker.check(hostEvents.size() == 3 && hostEvents[0].channel == Channel::Events && hostEvents[0].reliable &&
                      hostEvents[0].data.size() == 2 && hostEvents[1].channel == Channel::State &&
                      !hostEvents[1].reliable && hostEvents[2].data[0] == 3,
                  "loopback_delivers_in_order_with_channel_and_reliability");
    PeerStatistics statistics;
    checker.check(guest.peerStatistics(toHost, statistics) && statistics.bytesSent == 4 &&
                      statistics.packetsSent == 3 && host.peerStatistics(toGuest, statistics) &&
                      statistics.bytesReceived == 4,
                  "loopback_counts_bytes_and_packets");
    checker.check(!guest.send(999, Channel::Events, first, 2, true) &&
                      !guest.send(toHost, static_cast<Channel>(9), first, 2, true),
                  "loopback_refuses_an_unknown_peer_and_channel");

    // a second guest beyond the host's limit of two, then a leave
    LoopbackTransport guestTwo(network);
    LoopbackTransport guestThree(network);
    const PeerId two = guestTwo.connect({"loopback", host.listeningPort()}, &error);
    checker.check(two != kInvalidPeer && guestThree.connect({"loopback", host.listeningPort()}, &error) == kInvalidPeer,
                  "loopback_honours_the_peer_limit");
    guest.send(toHost, Channel::Events, second, 1, true);
    guest.disconnect(toHost, 77);
    hostEvents.clear();
    guestEvents.clear();
    host.poll(hostEvents);
    guest.poll(guestEvents);
    bool dataBeforeClose = false;
    bool hostSawClose = false;
    for (const Event& event : hostEvents) {
        if (event.type == EventType::Received && event.peer == toGuest) dataBeforeClose = !hostSawClose;
        if (event.type == EventType::Disconnected && event.peer == toGuest) hostSawClose = event.reason == 77;
    }
    checker.check(dataBeforeClose && hostSawClose, "loopback_disconnect_comes_after_the_data_and_carries_its_reason");
    checker.check(!guestEvents.empty() && guestEvents.back().type == EventType::Disconnected &&
                      !guest.send(toHost, Channel::Events, second, 1, true),
                  "loopback_the_closing_end_sees_it_and_can_no_longer_send");

    // a transport that goes away takes its peers with it
    guestTwo.shutdown();
    hostEvents.clear();
    host.poll(hostEvents);
    checker.check(hostEvents.size() == 1 && hostEvents[0].type == EventType::Disconnected,
                  "loopback_shutdown_disconnects_peers");
}

// ---------------------------------------------------------------------------------------------------------------
// The simulated link

namespace {

struct SimulationResult {
    uint64_t deliveryHash = 0;
    uint64_t dropHash = 0;
    int unreliableSent = 0;
    int unreliableDelivered = 0;
    int duplicatesDelivered = 0;
    int reordered = 0;
    int reliableSent = 0;
    int reliableDelivered = 0;
    bool reliableInOrder = true;
    int unreliableLatencyMin = 1 << 30;
    int unreliableLatencyMax = 0;
    uint64_t retransmitted = 0;
};

// 600 ticks of one unreliable packet a tick and a reliable one every ten, over a loopback pair with the sender's end
// wrapped, then until the link is empty
SimulationResult simulate(const SimulatedLinkConfig& config) {
    LoopbackNetwork network;
    SimulatedLink sender(std::make_unique<LoopbackTransport>(network), config);
    LoopbackTransport receiver(network);
    std::string error;
    receiver.listen(2000, 1, &error);
    const PeerId peer = sender.connect({"loopback", 2000}, &error);
    std::vector<Event> events;
    sender.poll(events);
    receiver.poll(events);
    events.clear();

    SimulationResult result;
    result.deliveryHash = 0xCBF29CE484222325ull;
    std::set<uint32_t> seen;
    uint32_t highest = 0;
    uint32_t expectedIndex = 0;
    const int sendTicks = 600;
    for (uint64_t tick = 0; tick < 4000; ++tick) {
        sender.setTick(tick);
        if (tick < sendTicks) {
            uint8_t state[8];
            const uint32_t seq = static_cast<uint32_t>(tick) + 1;
            for (int index = 0; index < 4; ++index) {
                state[index] = static_cast<uint8_t>(seq >> (8 * index));
                state[4 + index] = static_cast<uint8_t>(tick >> (8 * index));
            }
            sender.send(peer, Channel::State, state, sizeof(state), false);
            ++result.unreliableSent;
            if (tick % 10 == 0) {
                uint8_t event[8];
                const uint32_t index = static_cast<uint32_t>(result.reliableSent++);
                for (int part = 0; part < 4; ++part) {
                    event[part] = static_cast<uint8_t>(index >> (8 * part));
                    event[4 + part] = static_cast<uint8_t>(tick >> (8 * part));
                }
                sender.send(peer, Channel::Events, event, sizeof(event), true);
            }
        } else if (sender.queuedCount() == 0) {
            break;
        }
        events.clear();
        sender.poll(events);
        receiver.poll(events);
        for (const Event& event : events) {
            if (event.type != EventType::Received) continue;
            uint32_t number = 0;
            uint32_t sentTick = 0;
            for (int part = 0; part < 4; ++part) {
                number |= static_cast<uint32_t>(event.data[part]) << (8 * part);
                sentTick |= static_cast<uint32_t>(event.data[4 + part]) << (8 * part);
            }
            result.deliveryHash =
                (result.deliveryHash ^ (tick * 31 + static_cast<uint64_t>(event.channel) * 7 + number)) *
                0x100000001B3ull;
            if (event.channel == Channel::State) {
                ++result.unreliableDelivered;
                if (!seen.insert(number).second) ++result.duplicatesDelivered;
                if (number < highest) ++result.reordered;
                highest = std::max(highest, number);
                const int latency = static_cast<int>(tick - sentTick);
                result.unreliableLatencyMin = std::min(result.unreliableLatencyMin, latency);
                result.unreliableLatencyMax = std::max(result.unreliableLatencyMax, latency);
            } else {
                ++result.reliableDelivered;
                result.reliableInOrder = result.reliableInOrder && number == expectedIndex++;
            }
        }
    }
    result.dropHash = sender.counters().dropHash;
    result.retransmitted = sender.counters().retransmitted;
    return result;
}

}  // namespace

void checkSimulatedLink(Checker& checker) {
    // the settings' text
    SimulatedLinkConfig parsed;
    std::string error;
    const bool good =
        parseSimulatedLinkConfig("latency_ms=80,jitter_ms=10,loss=0.05,dup=0.01,seed=7,tick_ms=10", parsed, &error);
    checker.check(good && parsed.latencyMilliseconds == 80 && parsed.jitterMilliseconds == 10 && parsed.loss == 0.05 &&
                      parsed.duplication == 0.01 && parsed.seed == 7 && parsed.millisecondsPerTick == 10,
                  "sim_parses_every_key");
    SimulatedLinkConfig untouched;
    const char* bad[] = {"loss=2", "foo=1", "latency_ms=abc", "seed=-1", "latency_ms", "tick_ms=0", "dup=-0.1"};
    bool allRefused = true;
    for (const char* text : bad)
        allRefused = allRefused && !parseSimulatedLinkConfig(text, untouched, &error) && !error.empty();
    checker.check(allRefused && untouched.latencyMilliseconds == 0, "sim_refuses_bad_settings");

    // no settings: everything through at once, in order
    SimulatedLinkConfig plain;
    const SimulationResult straight = simulate(plain);
    checker.check(straight.unreliableDelivered == 600 && straight.reliableDelivered == 60 && straight.reliableInOrder &&
                      straight.unreliableLatencyMax == 0 && straight.reordered == 0,
                  "sim_without_settings_changes_nothing");

    // a fixed latency is exactly that many ticks
    SimulatedLinkConfig fixed;
    fixed.latencyMilliseconds = 50;
    fixed.millisecondsPerTick = 10;
    const SimulationResult delayed = simulate(fixed);
    checker.check(delayed.unreliableDelivered == 600 && delayed.unreliableLatencyMin == 5 &&
                      delayed.unreliableLatencyMax == 5 && delayed.reliableInOrder && delayed.reliableDelivered == 60,
                  "sim_fixed_latency_is_exact");

    // the whole set of effects, under one seed
    SimulatedLinkConfig rough;
    rough.latencyMilliseconds = 40;
    rough.jitterMilliseconds = 30;
    rough.loss = 0.2;
    rough.duplication = 0.1;
    rough.seed = 12345;
    rough.millisecondsPerTick = 10;
    const SimulationResult first = simulate(rough);
    const SimulationResult second = simulate(rough);
    SimulatedLinkConfig otherSeed = rough;
    otherSeed.seed = 54321;
    const SimulationResult third = simulate(otherSeed);

    const int dropped = first.unreliableSent - (first.unreliableDelivered - first.duplicatesDelivered);
    checker.check(dropped > 90 && dropped < 150, "sim_loss_is_about_the_setting",
                  "dropped=" + std::to_string(dropped) + " of 600");
    checker.check(first.duplicatesDelivered > 20 && first.duplicatesDelivered < 100, "sim_duplicates_come_out",
                  "duplicates=" + std::to_string(first.duplicatesDelivered));
    checker.check(first.reordered > 0, "sim_jitter_reorders_unreliable_packets",
                  "reordered=" + std::to_string(first.reordered));
    checker.check(first.unreliableLatencyMin >= 1 && first.unreliableLatencyMax <= 7,
                  "sim_unreliable_delay_stays_within_latency_and_jitter",
                  "min=" + std::to_string(first.unreliableLatencyMin) +
                      " max=" + std::to_string(first.unreliableLatencyMax));
    checker.check(first.reliableDelivered == 60 && first.reliableInOrder && first.retransmitted > 0,
                  "sim_reliable_packets_arrive_in_order_whatever_the_loss",
                  "retransmitted=" + std::to_string(first.retransmitted));

    // the repeatability proof: the same seed gives the same deliveries tick for tick, another seed does not
    char text[200];
    std::snprintf(text, sizeof(text), "delivery_hash=%016llx drop_hash=%016llx",
                  static_cast<unsigned long long>(first.deliveryHash), static_cast<unsigned long long>(first.dropHash));
    checker.check(first.deliveryHash == second.deliveryHash && first.dropHash == second.dropHash,
                  "sim_same_seed_same_run", text);
    checker.check(first.deliveryHash != third.deliveryHash && first.dropHash != third.dropHash,
                  "sim_another_seed_another_run");

    // a disconnect leaves after the data sent before it
    LoopbackNetwork network;
    SimulatedLinkConfig slow;
    slow.latencyMilliseconds = 30;
    slow.millisecondsPerTick = 10;
    SimulatedLink sender(std::make_unique<LoopbackTransport>(network), slow);
    LoopbackTransport receiver(network);
    receiver.listen(3000, 1, &error);
    const PeerId peer = sender.connect({"loopback", 3000}, &error);
    std::vector<Event> events;
    sender.poll(events);
    receiver.poll(events);
    const uint8_t byte = 9;
    for (int index = 0; index < 5; ++index) sender.send(peer, Channel::Events, &byte, 1, true);
    sender.disconnect(peer, 5);
    events.clear();
    int received = 0;
    bool closedAfterAll = false;
    for (uint64_t tick = 0; tick < 20; ++tick) {
        sender.setTick(tick);
        sender.poll(events);
        std::vector<Event> there;
        receiver.poll(there);
        for (const Event& event : there) {
            if (event.type == EventType::Received) ++received;
            if (event.type == EventType::Disconnected) closedAfterAll = received == 5 && event.reason == 5;
        }
    }
    checker.check(closedAfterAll, "sim_disconnect_leaves_after_the_data_before_it");
}

// ---------------------------------------------------------------------------------------------------------------
// Discovery

void checkDiscovery(Checker& checker) {
    FakeDiscoveryBoard board;
    FakeDiscovery hostSide(board, "192.168.1.10");
    FakeDiscovery guestSide(board, "192.168.1.20");
    std::string error;
    ServiceInfo service;
    service.name = "Sam's game";
    service.port = 7777;
    service.text = {{"version", "1"}, {"players", "1/4"}};
    ServiceInfo nameless;
    nameless.port = 1;
    checker.check(!hostSide.announce(nameless, &error), "discovery_refuses_a_service_without_a_name");
    ServiceInfo large = service;
    large.text["big"] = std::string(kMaxDiscoveryTextBytes, 'x');
    checker.check(!hostSide.announce(large, &error), "discovery_refuses_a_text_record_that_is_too_large");

    std::vector<DiscoveryEvent> events;
    guestSide.browse(&error);
    guestSide.poll(events);
    checker.check(events.empty(), "discovery_nothing_announced_nothing_found");
    checker.check(hostSide.announce(service, &error), "discovery_announces");
    guestSide.poll(events);
    checker.check(events.size() == 1 && events[0].type == DiscoveryEventType::Found &&
                      events[0].service.name == "Sam's game" && events[0].service.address == "192.168.1.10" &&
                      events[0].service.port == 7777 && events[0].service.text.at("players") == "1/4",
                  "discovery_found_with_address_port_and_text");
    events.clear();
    guestSide.poll(events);
    checker.check(events.empty(), "discovery_reports_a_service_once");
    hostSide.withdraw();
    guestSide.poll(events);
    checker.check(events.size() == 1 && events[0].type == DiscoveryEventType::Lost &&
                      events[0].service.name == "Sam's game",
                  "discovery_lost_when_withdrawn");
    hostSide.announce(service, &error);
    guestSide.stopBrowsing();
    events.clear();
    guestSide.browse(&error);
    guestSide.poll(events);
    checker.check(events.size() == 1 && events[0].type == DiscoveryEventType::Found,
                  "discovery_browsing_late_finds_what_is_there");
}

// ---------------------------------------------------------------------------------------------------------------

int runSelfCheck() {
    Checker checker;
    checkFraming(checker);
    checkLoopback(checker);
    checkSimulatedLink(checker);
    checkDiscovery(checker);
    checkHandshake(checker);
    checkSessionFuzz(checker);
    checkEnet(checker);
    std::printf("NET-SELF-CHECK passed=%d failed=%d\n", checker.passed, checker.failed);
    std::fflush(stdout);
    return checker.failed == 0 ? 0 : 1;
}

int runBonjourCheck() {
#if defined(__APPLE__)
    BonjourDiscovery announcer;
    BonjourDiscovery browser;
    std::string error;
    ServiceInfo service;
    char name[64];
    std::snprintf(name, sizeof(name), "zd-net-test-%d",
                  static_cast<int>(std::chrono::steady_clock::now().time_since_epoch().count() % 100000));
    service.name = name;
    service.port = 43210;
    service.text = {{"version", "1"}, {"players", "1/4"}};
    if (!announcer.announce(service, &error) || !browser.browse(&error)) {
        std::printf("NET-BONJOUR result=FAIL what=\"%s\"\n", error.c_str());
        return 1;
    }
    std::vector<DiscoveryEvent> events;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    const DiscoveryEvent* found = nullptr;
    while (found == nullptr && std::chrono::steady_clock::now() < deadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        browser.poll(events);
        for (const DiscoveryEvent& event : events) {
            if (event.type == DiscoveryEventType::Found && event.service.name == service.name) found = &event;
        }
    }
    if (found == nullptr) {
        std::printf("NET-BONJOUR result=FAIL what=\"the announced service was not found in 15 s\"\n");
        return 1;
    }
    const bool right = found->service.port == 43210 && found->service.text.count("players") != 0 &&
                       found->service.text.at("players") == "1/4" && !found->service.address.empty();
    std::printf("NET-BONJOUR result=%s name=%s address=%s port=%u text_fields=%zu\n", right ? "ok" : "FAIL",
                found->service.name.c_str(), found->service.address.c_str(), static_cast<unsigned>(found->service.port),
                found->service.text.size());
    // gone when withdrawn
    announcer.withdraw();
    bool lost = false;
    const auto lostDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (!lost && std::chrono::steady_clock::now() < lostDeadline) {
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
        events.clear();
        browser.poll(events);
        for (const DiscoveryEvent& event : events)
            lost = lost || (event.type == DiscoveryEventType::Lost && event.service.name == service.name);
    }
    std::printf("NET-BONJOUR lost=%d\n", lost ? 1 : 0);
    return right && lost ? 0 : 1;
#else
    std::printf("NET-BONJOUR result=skipped what=\"Bonjour is macOS only\"\n");
    return 0;
#endif
}

}  // namespace Host::Tools::Net
