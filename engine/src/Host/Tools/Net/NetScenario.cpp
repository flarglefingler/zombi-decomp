#include "Tools/Net/NetScenario.h"

#include <algorithm>
#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <thread>

#include "Network/EnetTransport.h"

namespace Host::Tools::Net {

using namespace Host::Network;

namespace {

// What the two sides send each other (inside the session's Application packets)
enum class Kind : uint8_t {
    State = 1,  // unreliable: [kind][seq u32][echo u32], one a frame
    Event = 2,  // reliable: [kind][index u32]
    Done = 3,   // reliable, after the last event: [kind][states sent][events sent][dropped][duplicated]
};

void putU32(std::vector<uint8_t>& out, uint32_t value) {
    for (int index = 0; index < 4; ++index) out.push_back(static_cast<uint8_t>(value >> (8 * index)));
}

uint32_t getU32(const std::vector<uint8_t>& data, size_t offset) {
    uint32_t value = 0;
    for (int index = 0; index < 4; ++index) value |= static_cast<uint32_t>(data[offset + index]) << (8 * index);
    return value;
}

// What one side counted
struct Tally {
    // sent
    uint32_t statesSent = 0;
    uint32_t eventsSent = 0;
    std::vector<int> frameOfState;  // by sequence number: the frame it was sent in, for the round trip
    // received
    uint32_t statesReceived = 0;  // distinct sequence numbers
    uint32_t duplicates = 0;
    uint32_t reordered = 0;
    uint32_t highestSeq = 0;
    std::vector<bool> seen;
    uint32_t lastPeerSeq = 0;
    uint32_t eventsReceived = 0;
    bool eventsInOrder = true;
    // the round trip as the frames count it
    uint64_t roundTripFramesTotal = 0;
    uint32_t roundTripSamples = 0;
    int roundTripFramesMax = 0;
    // what the peer said at its end
    bool peerDone = false;
    uint32_t peerStatesSent = 0;
    uint32_t peerEventsSent = 0;
    uint32_t peerDropped = 0;
    uint32_t peerDuplicated = 0;
};

void say(const char* format, ...) __attribute__((format(printf, 1, 2)));
void say(const char* format, ...) {
    va_list arguments;
    va_start(arguments, format);
    std::vprintf(format, arguments);
    va_end(arguments);
    std::fflush(stdout);
}

std::string quoted(const std::string& text) {
    std::string result = "\"";
    for (const char character : text) result += character == '"' ? '\'' : character;
    return result + "\"";
}

void receive(Tally& tally, const SessionEvent& event, int frame, int frames) {
    const std::vector<uint8_t>& data = event.data;
    if (data.empty()) return;
    const Kind kind = static_cast<Kind>(data[0]);
    if (kind == Kind::State && data.size() == 9) {
        const uint32_t seq = getU32(data, 1);
        const uint32_t echo = getU32(data, 5);
        if (seq == 0 || seq > static_cast<uint32_t>(frames)) return;
        if (tally.seen.size() <= seq) tally.seen.resize(seq + 1, false);
        if (tally.seen[seq]) {
            ++tally.duplicates;
        } else {
            tally.seen[seq] = true;
            ++tally.statesReceived;
            if (seq < tally.highestSeq) ++tally.reordered;
        }
        tally.highestSeq = std::max(tally.highestSeq, seq);
        tally.lastPeerSeq = std::max(tally.lastPeerSeq, seq);
        if (echo > 0 && echo < tally.frameOfState.size()) {
            const int trip = frame - tally.frameOfState[echo];
            tally.roundTripFramesTotal += static_cast<uint64_t>(trip);
            ++tally.roundTripSamples;
            tally.roundTripFramesMax = std::max(tally.roundTripFramesMax, trip);
        }
    } else if (kind == Kind::Event && data.size() == 5) {
        if (getU32(data, 1) != tally.eventsReceived) tally.eventsInOrder = false;
        ++tally.eventsReceived;
    } else if (kind == Kind::Done && data.size() == 17) {
        tally.peerDone = true;
        tally.peerStatesSent = getU32(data, 1);
        tally.peerEventsSent = getU32(data, 5);
        tally.peerDropped = getU32(data, 9);
        tally.peerDuplicated = getU32(data, 13);
    }
}

}  // namespace

int runScenario(const ScenarioOptions& options) {
    const char* role = options.host ? "host" : "guest";
    SimulatedLink* link = nullptr;
    std::unique_ptr<Transport> transport = std::make_unique<EnetTransport>();
    if (options.simulate) {
        SimulatedLinkConfig simulation = options.simulation;
        simulation.millisecondsPerTick = options.frameMilliseconds;
        auto simulated = std::make_unique<SimulatedLink>(std::move(transport), simulation);
        link = simulated.get();
        transport = std::move(simulated);
    }
    SessionIdentity identity;
    identity.protocolVersion = options.protocolVersion;
    identity.buildId = options.buildId;
    identity.dataFingerprint.fill(options.fingerprintByte);
    identity.playerName = options.playerName.empty() ? role : options.playerName;
    Session session(std::move(transport), identity);

    std::string error;
    if (options.host) {
        if (!session.host(options.port, &error)) {
            say("NET-ERROR role=%s what=%s\n", role, quoted(error).c_str());
            return 2;
        }
        say("NET-LISTENING port=%u\n", static_cast<unsigned>(session.transport().listeningPort()));
    } else if (!session.join(Address{options.address, options.port}, &error)) {
        say("NET-ERROR role=%s what=%s\n", role, quoted(error).c_str());
        return 2;
    }

    const int frames = options.frames;
    const int frameMilliseconds = options.frameMilliseconds;
    // how long to go on listening after the peer's last word, so a delayed packet can still arrive
    double lingerMilliseconds = 300;
    if (options.simulate) {
        lingerMilliseconds += 2.0 * (options.simulation.latencyMilliseconds + options.simulation.jitterMilliseconds);
    }
    const int lingerFrames = static_cast<int>(lingerMilliseconds / frameMilliseconds) + 1;
    const int maxFrames = options.timeoutSeconds * 1000 / frameMilliseconds;

    Tally tally;
    tally.frameOfState.assign(static_cast<size_t>(frames) + 2, 0);
    bool inSession = false;
    bool peerLeft = false;
    PeerStatistics statistics;
    bool haveStatistics = false;
    bool doneSent = false;
    std::string failure;  // set at the end of the loop
    uint8_t peerId = kNoPlayer;
    int streamFrame = 0;
    int lingerStart = -1;
    int frame = 0;
    std::vector<SessionEvent> events;

    auto pump = [&] {
        events.clear();
        // Simulated pings must occupy the same place in the seeded send sequence even if the
        // two processes start a frame apart. The outer frame still drives delivery and timeout.
        const int sessionFrame = link ? streamFrame : frame;
        session.update(static_cast<uint64_t>(sessionFrame) * frameMilliseconds, events);
    };

    for (; frame < maxFrames; ++frame) {
        if (link != nullptr) link->setTick(static_cast<uint64_t>(frame));
        pump();
        for (const SessionEvent& event : events) {
            if (event.type == SessionEventType::JoinAccepted) {
                inSession = true;
                peerId = kHostPlayerId;
                say("NET-HANDSHAKE role=guest result=accepted player_id=%u players=%zu\n",
                    static_cast<unsigned>(event.playerId), event.players.size());
            } else if (event.type == SessionEventType::JoinRefused) {
                say("NET-HANDSHAKE role=guest result=refused reason=%s code=%u text=%s\n", reasonName(event.reason),
                    static_cast<unsigned>(event.reason), quoted(event.text).c_str());
                return 3;
            } else if (event.type == SessionEventType::PlayerJoined && options.host) {
                inSession = true;
                peerId = event.playerId;
                say("NET-HANDSHAKE role=host result=accepted player_id=%u name=%s\n",
                    static_cast<unsigned>(event.playerId), quoted(event.text).c_str());
            } else if (event.type == SessionEventType::PlayerLeft) {
                peerLeft = true;
                say("NET-PLAYER-LEFT role=%s player_id=%u reason=%s\n", role, static_cast<unsigned>(event.playerId),
                    reasonName(event.reason));
            } else if (event.type == SessionEventType::HostQuit || event.type == SessionEventType::ConnectionLost) {
                peerLeft = true;
            } else if (event.type == SessionEventType::Received) {
                receive(tally, event, frame, frames);
            }
        }
        // the peer's statistics, as long as it is there to ask
        if (inSession && !peerLeft) haveStatistics = session.playerStatistics(peerId, statistics) || haveStatistics;
        // a peer that left before both sides were done ends the run; one that left after waits for the lingering
        if (peerLeft && !(doneSent && tally.peerDone)) break;

        if (inSession && !peerLeft) {
            if (streamFrame < frames) {
                const uint32_t seq = static_cast<uint32_t>(streamFrame) + 1;
                std::vector<uint8_t> state = {static_cast<uint8_t>(Kind::State)};
                putU32(state, seq);
                putU32(state, tally.lastPeerSeq);
                tally.frameOfState[seq] = frame;
                session.send(peerId, Channel::State, state.data(), state.size(), false);
                ++tally.statesSent;
                if (streamFrame % options.eventEvery == 0) {
                    std::vector<uint8_t> event = {static_cast<uint8_t>(Kind::Event)};
                    putU32(event, tally.eventsSent);
                    session.send(peerId, Channel::Events, event.data(), event.size(), true);
                    ++tally.eventsSent;
                }
                ++streamFrame;
            } else if (!doneSent) {
                std::vector<uint8_t> done = {static_cast<uint8_t>(Kind::Done)};
                putU32(done, tally.statesSent);
                putU32(done, tally.eventsSent);
                putU32(done, link != nullptr ? static_cast<uint32_t>(link->counters().droppedStates) : 0);
                putU32(done, link != nullptr ? static_cast<uint32_t>(link->counters().duplicatedStates) : 0);
                session.send(peerId, Channel::Events, done.data(), done.size(), true);
                doneSent = true;
            }
        }
        if (doneSent && tally.peerDone) {
            if (lingerStart < 0) lingerStart = frame;
            if (frame - lingerStart >= lingerFrames) break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(frameMilliseconds));
    }

    const bool finished = doneSent && tally.peerDone;
    if (!finished) failure = peerLeft ? "the peer left early" : (inSession ? "timeout" : "nobody joined");

    // what the peer's own counts explain
    const int stateLoss = static_cast<int>(tally.peerStatesSent) - static_cast<int>(tally.statesReceived);
    const int lossUnexplained = stateLoss - static_cast<int>(tally.peerDropped);
    const int duplicatesUnexplained = static_cast<int>(tally.duplicates) - static_cast<int>(tally.peerDuplicated);
    const bool eventsComplete = tally.eventsReceived == tally.peerEventsSent;
    const bool pass = finished && tally.eventsInOrder && eventsComplete && lossUnexplained == 0 &&
                      duplicatesUnexplained == 0 && tally.peerStatesSent == static_cast<uint32_t>(frames);

    const double roundTripFramesMean =
        tally.roundTripSamples == 0 ? 0.0 : static_cast<double>(tally.roundTripFramesTotal) / tally.roundTripSamples;
    say("NET-STATES role=%s sent=%u received=%u peer_sent=%u loss=%d dropped_by_peer=%u loss_unexplained=%d "
        "duplicates=%u duplicated_by_peer=%u reordered=%u\n",
        role, tally.statesSent, tally.statesReceived, tally.peerStatesSent, stateLoss, tally.peerDropped,
        lossUnexplained, tally.duplicates, tally.peerDuplicated, tally.reordered);
    say("NET-EVENTS role=%s sent=%u received=%u peer_sent=%u in_order=%d\n", role, tally.eventsSent,
        tally.eventsReceived, tally.peerEventsSent, tally.eventsInOrder ? 1 : 0);
    say("NET-ROUNDTRIP role=%s frames_mean=%.2f frames_max=%d frame_ms=%d enet_rtt_ms=%u enet_rtt_variance_ms=%u\n",
        role, roundTripFramesMean, tally.roundTripFramesMax, frameMilliseconds,
        haveStatistics ? statistics.roundTripMilliseconds : 0,
        haveStatistics ? statistics.roundTripVarianceMilliseconds : 0);
    if (haveStatistics) {
        say("NET-STATS role=%s bytes_sent=%llu bytes_received=%llu packets_sent=%llu packets_received=%llu "
            "enet_loss=%.4f\n",
            role, static_cast<unsigned long long>(statistics.bytesSent),
            static_cast<unsigned long long>(statistics.bytesReceived),
            static_cast<unsigned long long>(statistics.packetsSent),
            static_cast<unsigned long long>(statistics.packetsReceived), statistics.lossFraction);
    }
    if (link != nullptr) {
        const SimulatedLinkCounters& counters = link->counters();
        say("NET-SIM role=%s sends=%llu dropped=%llu duplicated=%llu retransmitted=%llu drop_hash=%016llx\n", role,
            static_cast<unsigned long long>(counters.sends),
            static_cast<unsigned long long>(counters.droppedUnreliable),
            static_cast<unsigned long long>(counters.duplicated),
            static_cast<unsigned long long>(counters.retransmitted),
            static_cast<unsigned long long>(counters.dropHash));
    }
    if (failure.empty()) failure = "the counts or the order are wrong";
    say("NET-RESULT role=%s pass=%d%s%s\n", role, pass ? 1 : 0,
        pass ? "" : " reason=", pass ? "" : quoted(failure).c_str());

    // a guest says goodbye and gives the packet time to go; the host waits to hear it
    if (!options.host) {
        session.leave();
        for (int step = 0; step < 20; ++step) {
            if (link != nullptr) link->setTick(static_cast<uint64_t>(++frame));
            pump();
            std::this_thread::sleep_for(std::chrono::milliseconds(frameMilliseconds));
        }
    } else if (!peerLeft) {
        for (int step = 0; step < 300 && !peerLeft; ++step) {
            if (link != nullptr) link->setTick(static_cast<uint64_t>(++frame));
            pump();
            for (const SessionEvent& event : events) {
                if (event.type != SessionEventType::PlayerLeft) continue;
                peerLeft = true;
                say("NET-PLAYER-LEFT role=host player_id=%u reason=%s\n", static_cast<unsigned>(event.playerId),
                    reasonName(event.reason));
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(frameMilliseconds));
        }
    }
    return pass ? 0 : 1;
}

}  // namespace Host::Tools::Net
