#include "Sound/SLib/SLibStream.h"

#include <algorithm>
#include <atomic>
#include <cstring>

#include "Gear/Logging/Log.h"
#include "Gear/ThreadQos.h"

// The Streamer (SLibStream.h): the wave data of the voices, read on a background thread (0x5D3900).
//   Pcm              a wave loaded whole and kept (SLib's resident waves).
//   ResidentSource   a voice's Source over a Pcm: plays it, looping or not.
//   StreamSource     a voice's Source over a wave read from its archive a piece at a time into a ring.
//   Streamer         opens the Sources, and its thread loads the pending waves, refills the rings and lets go of the
//                    resident waves no new level state asked for.
// Docs: docs/formats/sound.md (Streaming), docs/after-finishing/lyn-log-codes.md (the 9004 and 9005 lines).

namespace LyN::Sound {

namespace {

constexpr size_t kRingSampleBits = 17;                         // a ring holds 2^17 samples
constexpr size_t kRingSamples = size_t(1) << kRingSampleBits;  // 2 s of 32 kHz stereo
constexpr size_t kReadBytes = 32 * 1024;                       // one streaming read
constexpr u32 kStreamAboveBytes = 4 * 1024 * 1024;             // longer waves are streamed wherever they live
constexpr auto kTrimDelay = std::chrono::seconds(30);          // a new level state opens its waves within this

// A voice starts once its ring is this full (half of it)
constexpr size_t kReadyFilledSamples = kRingSamples / 2;

// The room a stream's ring must have for the streaming thread to be woken: one read's worth of samples
constexpr size_t kWakeRoomSamples = kReadBytes / sizeof(i16);

// The block a read is cut to when the wave's format names none (16-bit mono: one sample)
constexpr u32 kDefaultBlockAlign = 2;

// The passes flush() makes at most (a Streamer without its thread loads and fills until nothing is left)
constexpr int kFlushPassLimit = 100000;

using WakeSignal = std::counting_semaphore<>;

}  // namespace

// A wave loaded whole.
struct Streamer::Pcm {
    std::vector<i16> samples;
    u32 channels = 0;
    u32 rate = 0;
    WaveFormat format;
    u64 generation = 0;  // the Streamer's generation when a voice last opened it (under its mutex)
    std::atomic<bool> loaded{false};
    std::atomic<bool> failed{false};
};

namespace {

class ResidentSource : public Source {
public:
    ResidentSource(std::shared_ptr<Streamer::Pcm> pcm, bool loop) : pcm_(std::move(pcm)), loop_(loop) {}

    u32 channels() const override { return pcm_->channels; }
    u32 sampleRate() const override { return pcm_->rate; }

    bool ready() const override { return pcm_->loaded.load(std::memory_order_acquire) || pcm_->failed.load(); }

    bool ended() const override {
        if (pcm_->failed.load()) return true;
        return pcm_->loaded.load(std::memory_order_acquire) && (frames() == 0 || (!loop_ && frame_ >= frames()));
    }

    u32 read(i16* destination, u32 wantedFrames) override {
        if (!pcm_->loaded.load(std::memory_order_acquire)) return 0;
        const size_t total = frames();
        if (total == 0) return 0;

        u32 done = 0;
        while (done < wantedFrames) {
            if (frame_ >= total) {
                if (!loop_) break;
                frame_ = 0;
            }

            const size_t count = std::min<size_t>(wantedFrames - done, total - frame_);
            std::memcpy(destination + size_t(done) * pcm_->channels, pcm_->samples.data() + frame_ * pcm_->channels,
                        count * pcm_->channels * sizeof(i16));
            frame_ += count;
            done += u32(count);
        }

        return done;
    }

private:
    size_t frames() const { return pcm_->channels ? pcm_->samples.size() / pcm_->channels : 0; }

    std::shared_ptr<Streamer::Pcm> pcm_;
    bool loop_;
    size_t frame_ = 0;
};

}  // namespace

// A wave read from its archive a piece at a time into a single-producer / single-consumer
// ring (the streaming thread writes, the audio thread reads).
class Streamer::StreamSource : public Source {
public:
    StreamSource(const LyN::BigFile::Archive& archive, const LyN::BigFile::Entry& entry, const WaveFormat& format,
                 bool loop, std::shared_ptr<WakeSignal> wake)
        : archive_(archive), entry_(entry), format_(format), loop_(loop), ring_(kRingSamples), wake_(std::move(wake)) {}

    u32 channels() const override { return format_.channels; }
    u32 sampleRate() const override { return format_.sampleRate; }

    bool ready() const override {
        const size_t filled = written_.load(std::memory_order_acquire) - read_.load(std::memory_order_relaxed);
        return eof_.load() || filled >= kReadyFilledSamples;
    }

    bool ended() const override {
        return eof_.load(std::memory_order_acquire) &&
               read_.load(std::memory_order_relaxed) == written_.load(std::memory_order_acquire);
    }

    u32 read(i16* destination, u32 frames) override {
        const size_t readPosition = read_.load(std::memory_order_relaxed);
        const size_t available = written_.load(std::memory_order_acquire) - readPosition;
        const size_t sampleCount = std::min<size_t>(available / format_.channels, frames) * format_.channels;

        for (size_t i = 0; i < sampleCount; i++) destination[i] = ring_[(readPosition + i) & (kRingSamples - 1)];
        read_.store(readPosition + sampleCount, std::memory_order_release);

        // The thread sleeps while the ring has less than a read's room: this read made it
        if (sampleCount && kRingSamples - available < kWakeRoomSamples &&
            kRingSamples - (available - sampleCount) >= kWakeRoomSamples)
            wake_->release();

        return u32(sampleCount / format_.channels);
    }

    // Streaming thread: one read if there's room. True if something was read.
    bool refill() {
        if (eof_.load()) return false;

        const size_t writePosition = written_.load(std::memory_order_relaxed);
        const size_t room = kRingSamples - (writePosition - read_.load(std::memory_order_acquire));
        const size_t block = format_.blockAlign ? format_.blockAlign : kDefaultBlockAlign;
        size_t wantedBytes = std::min(kReadBytes, room * sizeof(i16));

        wantedBytes -= wantedBytes % block;
        if (wantedBytes == 0) return false;

        const u64 bytesLeft = u64(format_.dataSize) - offset_;
        wantedBytes = size_t(std::min<u64>(wantedBytes, bytesLeft));

        std::vector<u8> bytes;
        try {
            bytes = archive_.read(entry_, u64(format_.dataOffset) + offset_, wantedBytes);
        } catch (const std::exception& e) {
            Gear::logCoded("Sound", Gear::Severity::Warning, 9004, "stream %s: %s", entry_.name.c_str(), e.what());
            eof_ = true;
            return false;
        }

        const size_t sampleCount = bytes.size() / sizeof(i16);
        for (size_t i = 0; i < sampleCount; i++) {
            i16 sample;
            std::memcpy(&sample, &bytes[i * sizeof(i16)], sizeof(i16));
            ring_[(writePosition + i) & (kRingSamples - 1)] = sample;
        }

        written_.store(writePosition + sampleCount, std::memory_order_release);
        offset_ += bytes.size();
        if (offset_ >= format_.dataSize || bytes.empty()) {
            if (loop_ && format_.dataSize > 0) {
                offset_ = 0;
            } else {
                eof_ = true;
            }
        }

        return true;
    }

private:
    const LyN::BigFile::Archive& archive_;
    const LyN::BigFile::Entry& entry_;
    WaveFormat format_;
    bool loop_;
    std::vector<i16> ring_;
    u64 offset_ = 0;  // next PCM byte to read
    std::atomic<size_t> written_{0};
    std::atomic<size_t> read_{0};
    std::atomic<bool> eof_{false};
    std::shared_ptr<WakeSignal> wake_;  // the streamer's (the audio thread's reads release it)
};

Streamer::Streamer(const LyN::BigFile::Library& library, bool background) : lib_(library) {
    if (background) thread_ = std::thread([this] { run(); });
}

Streamer::~Streamer() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        quit_ = true;
    }

    wake_->release();
    if (thread_.joinable()) thread_.join();
}

std::shared_ptr<Source> Streamer::open(u32 waveKey, const WaveFormat& format, bool loop) {
    if (!format.playable()) return nullptr;

    auto location = lib_.find(waveKey);
    if (!location) return nullptr;

    const bool stream = location->archive->path().filename().string().rfind("SndStream_", 0) == 0 ||
                        format.dataSize > kStreamAboveBytes;
    std::unique_lock<std::mutex> lock(mutex_);

    if (stream) {
        streams_.erase(
            std::remove_if(streams_.begin(), streams_.end(), [](const auto& weak) { return weak.expired(); }),
            streams_.end());

        // SND_MaxStream[PC] sizes the exe's read-request queue (twice the streams, at most 100: 0x5D4790), not a limit on
        // the streams: a request past it makes the queue grow (0x5D24A0 -> 0x5D20E0), so every stream plays
        auto source = std::make_shared<StreamSource>(*location->archive, *location->entry, format, loop, wake_);
        streams_.push_back(source);
        lock.unlock();
        wake_->release();

        return source;
    }

    auto& pcm = resident_[waveKey];
    if (pcm) pcm->generation = generation_;
    if (!pcm) {
        pcm = std::make_shared<Pcm>();
        pcm->channels = format.channels;
        pcm->rate = format.sampleRate;
        pcm->format = format;
        pcm->generation = generation_;
        loads_.push_back({waveKey, pcm});
        lock.unlock();
        wake_->release();
    }

    return std::make_shared<ResidentSource>(pcm, loop);
}

void Streamer::levelChanged() {
    std::lock_guard<std::mutex> lock(mutex_);
    generation_++;
    trimAt_ = std::chrono::steady_clock::now() + kTrimDelay;
    trimPending_ = true;
    wake_->release();  // (the thread's sleep ends at the new deadline)
}

size_t Streamer::activeStreams() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return size_t(std::count_if(streams_.begin(), streams_.end(), [](const auto& weak) { return !weak.expired(); }));
}

bool Streamer::work() {
    bool didWork = false;
    std::pair<u32, std::shared_ptr<Pcm>> job;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!loads_.empty()) {
            job = std::move(loads_.front());
            loads_.pop_front();
        }
    }

    if (job.second) {
        Pcm& pcm = *job.second;
        try {
            auto bytes = lib_.read(job.first);
            if (!bytes) throw Gear::LoadError("not in any archive");

            const WaveFormat& format = pcm.format;
            if (u64(format.dataOffset) + format.dataSize > bytes->size()) throw Gear::LoadError("truncated wave");

            pcm.samples.resize(format.dataSize / sizeof(i16));
            std::memcpy(pcm.samples.data(), bytes->data() + format.dataOffset, pcm.samples.size() * sizeof(i16));
            pcm.loaded.store(true, std::memory_order_release);
        } catch (const std::exception& e) {
            Gear::logCoded("Sound", Gear::Severity::Warning, 9005, "wave $k%08X (%s): %s", job.first,
                           lib_.nameOf(job.first).c_str(), e.what());
            pcm.failed = true;
        }

        didWork = true;
    }

    std::vector<std::shared_ptr<StreamSource>> active;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& weak : streams_) {
            if (auto stream = weak.lock()) active.push_back(std::move(stream));
        }
    }

    for (auto& stream : active) didWork |= stream->refill();
    return didWork;
}

void Streamer::flush() {
    for (int pass = 0; pass < kFlushPassLimit && work(); pass++) {}
}

void Streamer::run() {
    Gear::setThreadQos(Gear::ThreadQos::Utility);
    for (;;) {
        {
            std::unique_lock<std::mutex> lock(mutex_);
            if (quit_) return;

            if (trimPending_ && std::chrono::steady_clock::now() >= trimAt_) {
                trimPending_ = false;

                // The waves no voice holds (the map's pointer is the only one) and no open() asked
                // for since the level state changed
                for (auto it = resident_.begin(); it != resident_.end();) {
                    if (it->second.use_count() == 1 && it->second->generation < generation_)
                        it = resident_.erase(it);
                    else
                        ++it;
                }
            }
        }

        if (!work()) sleep();
    }
}

void Streamer::sleep() {
    bool trimPending;
    std::chrono::steady_clock::time_point trimAt;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (quit_) return;
        trimPending = trimPending_;
        trimAt = trimAt_;
    }

    // Nothing to read or fill: until a voice's stream opens or makes room (or the waves of an older level
    // state are due to go)
    if (trimPending)
        (void)wake_->try_acquire_until(trimAt);  // (a timeout and a release both lead to a look for work)
    else
        wake_->acquire();
    while (wake_->try_acquire()) {}
}

}  // namespace LyN::Sound
