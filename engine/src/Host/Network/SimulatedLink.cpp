#include "Network/SimulatedLink.h"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdlib>

namespace Host::Network {

namespace {

constexpr uint64_t kFnvPrime = 0x100000001B3ull;
constexpr uint64_t kFnvOffset = 0xCBF29CE484222325ull;

bool readNumber(const std::string& text, double& out) {
    if (text.empty()) return false;
    char* end = nullptr;
    errno = 0;
    const double value = std::strtod(text.c_str(), &end);
    if (errno != 0 || end != text.c_str() + text.size() || !std::isfinite(value)) return false;
    out = value;
    return true;
}

bool readSeed(const std::string& text, uint64_t& out) {
    if (text.empty() || text[0] == '-') return false;
    char* end = nullptr;
    errno = 0;
    const unsigned long long value = std::strtoull(text.c_str(), &end, 0);
    if (errno != 0 || end != text.c_str() + text.size()) return false;
    out = value;
    return true;
}

}  // namespace

bool parseSimulatedLinkConfig(const std::string& text, SimulatedLinkConfig& config, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    SimulatedLinkConfig result = config;
    size_t start = 0;
    while (start <= text.size()) {
        size_t comma = text.find(',', start);
        if (comma == std::string::npos) comma = text.size();
        const std::string item = text.substr(start, comma - start);
        start = comma + 1;
        if (item.empty()) continue;
        const size_t equals = item.find('=');
        if (equals == std::string::npos) return fail("'" + item + "' is not key=value");
        const std::string key = item.substr(0, equals);
        const std::string value = item.substr(equals + 1);
        double number = 0.0;
        if (key == "seed") {
            if (!readSeed(value, result.seed)) return fail("seed '" + value + "' is not a whole number");
            continue;
        }
        if (!readNumber(value, number)) return fail(key + " '" + value + "' is not a number");
        if (key == "latency_ms") {
            if (number < 0.0) return fail("latency_ms is below 0");
            result.latencyMilliseconds = number;
        } else if (key == "jitter_ms") {
            if (number < 0.0) return fail("jitter_ms is below 0");
            result.jitterMilliseconds = number;
        } else if (key == "loss") {
            if (number < 0.0 || number > 1.0) return fail("loss is outside 0 to 1");
            result.loss = number;
        } else if (key == "dup") {
            if (number < 0.0 || number > 1.0) return fail("dup is outside 0 to 1");
            result.duplication = number;
        } else if (key == "tick_ms") {
            if (number <= 0.0) return fail("tick_ms is not above 0");
            result.millisecondsPerTick = number;
        } else {
            return fail("unknown key '" + key + "'");
        }
    }
    config = result;
    return true;
}

SimulatedLink::SimulatedLink(std::unique_ptr<Transport> inner, const SimulatedLinkConfig& config)
    : inner_(std::move(inner)), config_(config), generatorState_(config.seed) {
    if (!(config_.millisecondsPerTick > 0.0)) config_.millisecondsPerTick = 1.0;
    counters_.dropHash = kFnvOffset;
}

uint64_t SimulatedLink::ticksFor(double milliseconds) const {
    return static_cast<uint64_t>(std::llround(milliseconds / config_.millisecondsPerTick));
}

double SimulatedLink::nextUniform() {
    // splitmix64: a small generator whose sequence is the same on every machine
    generatorState_ += 0x9E3779B97F4A7C15ull;
    uint64_t value = generatorState_;
    value = (value ^ (value >> 30)) * 0xBF58476D1CE4E5B9ull;
    value = (value ^ (value >> 27)) * 0x94D049BB133111EBull;
    value ^= value >> 31;
    return static_cast<double>(value >> 11) * (1.0 / 9007199254740992.0);
}

void SimulatedLink::enqueue(uint64_t dueTick, Pending&& pending) {
    uint64_t& lastForPeer = lastDueForPeer_[pending.peer];
    lastForPeer = std::max(lastForPeer, dueTick);
    queue_.emplace(Key{dueTick, order_++}, std::move(pending));
}

bool SimulatedLink::listen(uint16_t port, uint32_t maxPeers, std::string* error) {
    return inner_->listen(port, maxPeers, error);
}

PeerId SimulatedLink::connect(const Address& address, std::string* error) { return inner_->connect(address, error); }

void SimulatedLink::disconnect(PeerId peer, uint32_t reason) {
    const auto last = lastDueForPeer_.find(peer);
    Pending pending;
    pending.peer = peer;
    pending.isDisconnect = true;
    pending.reason = reason;
    enqueue(last == lastDueForPeer_.end() ? tick_ : std::max(tick_, last->second), std::move(pending));
}

bool SimulatedLink::send(PeerId peer, Channel channel, const uint8_t* data, size_t size, bool reliable) {
    PeerStatistics known;
    if (!inner_->peerStatistics(peer, known)) return false;
    ++counters_.sends;

    // Four draws for every send, so the stream does not depend on the settings or on what the packet is
    const double lossRoll = nextUniform();
    const double jitterRoll = nextUniform();
    const double duplicateRoll = nextUniform();
    const double duplicateJitterRoll = nextUniform();
    auto delayFor = [&](double roll) {
        const double delay = config_.latencyMilliseconds + (roll * 2.0 - 1.0) * config_.jitterMilliseconds;
        return ticksFor(std::max(delay, 0.0));
    };

    Pending pending;
    pending.peer = peer;
    pending.channel = channel;
    pending.reliable = reliable;
    pending.data.assign(data, data + size);
    uint64_t due = tick_ + delayFor(jitterRoll);

    if (reliable) {
        if (lossRoll < config_.loss) {
            ++counters_.retransmitted;
            const uint64_t retransmit = ticksFor(2.0 * (config_.latencyMilliseconds + config_.jitterMilliseconds));
            due += std::max<uint64_t>(retransmit, 1);
        }
        // a reliable ordered stream: nothing passes the packet before it on the same channel
        uint64_t& last = lastReliableDue_[{peer, static_cast<uint8_t>(channel)}];
        due = std::max(due, last);
        last = due;
    } else {
        if (lossRoll < config_.loss) {
            ++counters_.droppedUnreliable;
            if (channel == Channel::State) ++counters_.droppedStates;
            counters_.dropHash = (counters_.dropHash ^ counters_.sends) * kFnvPrime;
            return true;
        }
        if (duplicateRoll < config_.duplication) {
            ++counters_.duplicated;
            if (channel == Channel::State) ++counters_.duplicatedStates;
            Pending copy = pending;
            enqueue(tick_ + delayFor(duplicateJitterRoll), std::move(copy));
        }
    }
    enqueue(due, std::move(pending));
    return true;
}

void SimulatedLink::release() {
    while (!queue_.empty() && queue_.begin()->first.first <= tick_) {
        Pending pending = std::move(queue_.begin()->second);
        queue_.erase(queue_.begin());
        ++counters_.released;
        if (pending.isDisconnect) {
            inner_->disconnect(pending.peer, pending.reason);
        } else {
            inner_->send(pending.peer, pending.channel, pending.data.data(), pending.data.size(), pending.reliable);
        }
    }
}

void SimulatedLink::poll(std::vector<Event>& events) {
    release();
    const size_t first = events.size();
    inner_->poll(events);
    // A peer that is gone takes the packets still queued for it with it
    for (size_t index = first; index < events.size(); ++index) {
        if (events[index].type != EventType::Disconnected) continue;
        const PeerId gone = events[index].peer;
        for (auto entry = queue_.begin(); entry != queue_.end();) {
            entry = entry->second.peer == gone ? queue_.erase(entry) : std::next(entry);
        }
        lastDueForPeer_.erase(gone);
        for (auto entry = lastReliableDue_.begin(); entry != lastReliableDue_.end();) {
            entry = entry->first.first == gone ? lastReliableDue_.erase(entry) : std::next(entry);
        }
    }
}

void SimulatedLink::flush() {
    release();
    inner_->flush();
}

void SimulatedLink::shutdown() {
    queue_.clear();
    lastReliableDue_.clear();
    lastDueForPeer_.clear();
    inner_->shutdown();
}

}  // namespace Host::Network
