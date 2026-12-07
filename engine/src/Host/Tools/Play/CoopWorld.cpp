#include "Tools/Play/CoopWorld.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>

#include "Gear/Logging/Trace.h"
#include "Network/CoopSession.h"
#include "Objects/GameObject.h"
#include "World/Objects.h"

namespace Host::Tools {

namespace {

// The host layer's world message (the first byte of a packet; 0xF0 is the join package's)
constexpr u8 kWorldPacket = 0xF1;

constexpr f64 kSendPeriodMilliseconds = 1000.0 / 30.0;  // 30 a second, as the zombies (was 20: coop.md 12.68)
constexpr f64 kShowDelayMilliseconds =
    70.0;  // a guest shows the world this far in the past (two sends and a margin; was 100)
constexpr size_t kObjectsPerPacket = 24;  // (52 bytes each: a packet fits one datagram, coop.md 12.68)
constexpr size_t kMaxSamples = 6;
constexpr size_t kOffsetWindow = 60;
constexpr f64 kOffsetSlewPerSecond =
    20.0;  // ms a second: how fast the offset in use follows a new least (coop.md 12.68)
constexpr f64 kOffsetSnapMilliseconds =
    400.0;  // ... and a least this far off is taken at once (the first, a host's new clock)
constexpr f64 kRestMilliseconds = 500.0;  // set for this long after an object's last state, so its rest place shows

// A matrix that moved less than this (a millimetre, a ten-thousandth of an axis) is not news
constexpr f32 kMoveEpsilon = 0.001f;
constexpr f32 kTurnEpsilon = 0.0001f;

// Ours (co-op, docs/after-finishing/coop.md 12.67): the weather manager's camera rain, each machine's own, placed at its own player's
// view every frame (docs/gameplay/weather.md 3: the cone VFX_Camera_Rain 06D0D2FF, the aim applications' VFX_CameraDRC_Rain 06D1172C
// and VFX_Camera_Rain_OnLens 06D0FDC4, of the kit's _kit_VFX_camera_rain.wor, 06D0FC5C). Sent, the host's cone stood round the host's
// body on a guest and fought the guest's own (two cones, flickering)
constexpr u32 kCameraRainWorld = 0x06D0FC5C;
constexpr u32 kCameraRainObjects[] = {0x06D0D2FF, 0x06D1172C, 0x06D0FDC4};

bool perMachine(const LyN::Objects::GameObject& object) {
    if (object.worldKey == kCameraRainWorld) return true;
    return std::find(std::begin(kCameraRainObjects), std::end(kCameraRainObjects), object.key()) !=
           std::end(kCameraRainObjects);
}

}  // namespace

CoopWorld::CoopWorld(LyN::World::Objects& objects, Network::CoopSession& session)
    : objects_(objects), session_(session) {
    if (session_.isHost()) {
        objects_.matrixObserverSet([this](const LyN::Objects::GameObject& object) {
            if (!perMachine(object)) pending_[object.key()] = matrixOf(object.matrix);
        });
    }
}

CoopWorld::~CoopWorld() { objects_.matrixObserverSet({}); }

CoopWorld::Matrix12 CoopWorld::matrixOf(const Gear::Mat4& matrix) {
    Matrix12 out;
    for (int row = 0; row < 3; row++)
        for (int column = 0; column < 4; column++) out.values[row * 4 + column] = matrix.at(row, column);

    return out;
}

void CoopWorld::hostFrame(f64 frameMilliseconds) {
    sendClock_ += frameMilliseconds;
    if (sendClock_ < kSendPeriodMilliseconds) return;
    sendClock_ -= kSendPeriodMilliseconds;

    std::vector<std::pair<u32, Matrix12>> moved;
    for (const auto& [key, matrix] : pending_) {
        const auto before = sent_.find(key);
        if (before != sent_.end()) {
            bool differs = false;
            for (int i = 0; i < 12; i++) {
                const f32 limit = (i % 4 == 3) ? kMoveEpsilon : kTurnEpsilon;
                differs = differs || std::fabs(before->second.values[i] - matrix.values[i]) > limit;
            }

            if (!differs) continue;
        }

        moved.emplace_back(key, matrix);
        sent_[key] = matrix;
    }

    pending_.clear();
    lastMoved_ = moved.size();
    Gear::trace(Gear::Channel::Coop, "coop world host moved=%zu\n", moved.size());

    const u32 hostMilliseconds = u32(session_.timeMilliseconds());
    for (size_t first = 0; first < moved.size(); first += kObjectsPerPacket) {
        const size_t count = std::min(kObjectsPerPacket, moved.size() - first);
        std::vector<u8> packet;
        packet.reserve(7 + count * 52);
        packet.push_back(kWorldPacket);
        auto put = [&](const void* data, size_t size) {
            const u8* bytes = static_cast<const u8*>(data);
            packet.insert(packet.end(), bytes, bytes + size);
        };
        put(&hostMilliseconds, sizeof hostMilliseconds);
        const u16 count16 = u16(count);
        put(&count16, sizeof count16);
        for (size_t i = first; i < first + count; i++) {
            put(&moved[i].first, sizeof(u32));
            put(&moved[i].second, sizeof(Matrix12));
        }

        session_.sendToAll(coop::Channel::State, packet.data(), packet.size(), false);
    }
}

void CoopWorld::guestFrame() {
    coop::Message message;
    while (session_.layerPoll(message)) {
        const std::vector<u8>& data = message.data;
        if (data.size() < 7 || data[0] != kWorldPacket) continue;

        u32 hostMilliseconds = 0;
        u16 count = 0;
        std::memcpy(&hostMilliseconds, data.data() + 1, sizeof hostMilliseconds);
        std::memcpy(&count, data.data() + 5, sizeof count);
        if (data.size() != 7 + size_t(count) * 52) continue;

        offsets_.push_back(f64(session_.timeMilliseconds()) - f64(hostMilliseconds));
        if (offsets_.size() > kOffsetWindow) offsets_.pop_front();
        offsetLeast_ = *std::min_element(offsets_.begin(), offsets_.end());
        if (!offsetKnown_ || std::fabs(offsetLeast_ - offset_) > kOffsetSnapMilliseconds) offset_ = offsetLeast_;
        offsetKnown_ = true;

        for (u16 i = 0; i < count; i++) {
            const u8* at = data.data() + 7 + size_t(i) * 52;
            u32 key = 0;
            Sample sample;
            sample.hostMilliseconds = hostMilliseconds;
            std::memcpy(&key, at, sizeof key);
            std::memcpy(&sample.matrix, at + 4, sizeof(Matrix12));

            std::deque<Sample>& track = tracks_[key];
            if (!track.empty() && track.back().hostMilliseconds >= hostMilliseconds) continue;

            track.push_back(sample);
            if (track.size() > kMaxSamples) track.pop_front();
        }
    }

    if (!offsetKnown_) return;

    const f64 now = f64(session_.timeMilliseconds());
    const f64 slew = kOffsetSlewPerSecond * std::clamp(now - lastFrameMilliseconds_, 0.0, 100.0) * 0.001;
    lastFrameMilliseconds_ = now;
    offset_ += std::clamp(offsetLeast_ - offset_, -slew, slew);

    const f64 shown = f64(session_.timeMilliseconds()) - offset_ - kShowDelayMilliseconds;
    size_t placed = 0;
    for (const auto& [key, track] : tracks_) {
        if (track.empty()) continue;

        LyN::Objects::GameObject* object = objects_.loadedObject(key);
        if (!object || perMachine(*object)) continue;

        const Sample* before = &track.front();
        const Sample* after = &track.back();
        for (size_t i = 0; i + 1 < track.size(); i++) {
            if (f64(track[i + 1].hostMilliseconds) >= shown) {
                before = &track[i];
                after = &track[i + 1];
                break;
            }
        }

        // An object that has been at rest a while is left to the guest's own gamecode: only what moves is set
        if (shown > f64(track.back().hostMilliseconds) + kRestMilliseconds) continue;

        Matrix12 result = after->matrix;
        if (shown <= f64(before->hostMilliseconds)) {
            result = before->matrix;
        } else if (shown < f64(after->hostMilliseconds)) {
            const f32 t =
                f32((shown - f64(before->hostMilliseconds)) / f64(after->hostMilliseconds - before->hostMilliseconds));
            for (int i = 0; i < 12; i++)
                result.values[i] = before->matrix.values[i] + (after->matrix.values[i] - before->matrix.values[i]) * t;
        }

        Gear::Mat4 matrix = object->matrix;
        for (int row = 0; row < 3; row++)
            for (int column = 0; column < 4; column++) matrix.at(row, column) = result.values[row * 4 + column];

        object->matrixSetM44(&matrix);
        placed++;
    }

    if (++traceTick_ % 60 == 0)
        Gear::trace(Gear::Channel::Coop, "coop world guest tracks=%zu placed=%zu\n", tracks_.size(), placed);
}

}  // namespace Host::Tools
