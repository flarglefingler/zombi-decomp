#include "Sound/SLib/SLibStream.h"

#include <algorithm>
#include <atomic>
#include <cstring>

#include "Gear/Logging/Log.h"
#include "Gear/Core/ThreadQos.h"

namespace LyN::Sound {

namespace {
constexpr size_t kRingSamples = size_t(1) << 17;  // 2 s of 32 kHz stereo
constexpr size_t kReadBytes = 32 * 1024;           // one streaming read
constexpr u32 kStreamAboveBytes = 4 * 1024 * 1024; // longer waves are streamed wherever they live
constexpr auto kTrimDelay = std::chrono::seconds(30);  // a new level state opens its waves within this

// The room a stream's ring must have for the streaming thread to be woken: one read's worth of samples
constexpr size_t kWakeRoomSamples = kReadBytes / sizeof(i16);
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

    u32 read(i16* dst, u32 want) override {
        if (!pcm_->loaded.load(std::memory_order_acquire)) return 0;
        const size_t total = frames();
        if (total == 0) return 0;
        u32 done = 0;
        while (done < want) {
            if (frame_ >= total) {
                if (!loop_) break;
                frame_ = 0;
            }

            const size_t n = std::min<size_t>(want - done, total - frame_);
            std::memcpy(dst + size_t(done) * pcm_->channels, pcm_->samples.data() + frame_ * pcm_->channels,
                        n * pcm_->channels * sizeof(i16));
            frame_ += n;
            done += u32(n);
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
    StreamSource(const LyN::BigFile::Archive& archive, const LyN::BigFile::Entry& entry, const WaveFormat& f, bool loop,
                 std::shared_ptr<WakeSignal> wake)
        : archive_(archive), entry_(entry), format_(f), loop_(loop), ring_(kRingSamples), wake_(std::move(wake)) {}

    u32 channels() const override { return format_.channels; }
    u32 sampleRate() const override { return format_.sampleRate; }
    bool ready() const override {
        const size_t filled = written_.load(std::memory_order_acquire) - read_.load(std::memory_order_relaxed);
        return eof_.load() || filled >= kRingSamples / 2;
    }

    bool ended() const override {
        return eof_.load(std::memory_order_acquire) &&
               read_.load(std::memory_order_relaxed) == written_.load(std::memory_order_acquire);
    }

    u32 read(i16* dst, u32 frames) override {
        const size_t r = read_.load(std::memory_order_relaxed);
        const size_t avail = written_.load(std::memory_order_acquire) - r;
        const size_t n = std::min<size_t>(avail / format_.channels, frames) * format_.channels;

        for (size_t i = 0; i < n; i++) dst[i] = ring_[(r + i) & (kRingSamples - 1)];
        read_.store(r + n, std::memory_order_release);

        // The thread sleeps while the ring has less than a read's room: this read made it
        if (n && kRingSamples - avail < kWakeRoomSamples && kRingSamples - (avail - n) >= kWakeRoomSamples)
            wake_->release();
        return u32(n / format_.channels);
    }

    // Streaming thread: one read if there's room. True if something was read.
    bool refill() {
        if (eof_.load()) return false;
        const size_t w = written_.load(std::memory_order_relaxed);
        const size_t room = kRingSamples - (w - read_.load(std::memory_order_acquire));
        const size_t block = format_.blockAlign ? format_.blockAlign : 2;
        size_t want = std::min(kReadBytes, room * sizeof(i16));

        want -= want % block;
        if (want == 0) return false;
        const u64 left = u64(format_.dataSize) - offset_;
        want = size_t(std::min<u64>(want, left));
        std::vector<u8> bytes;
        try {
            bytes = archive_.read(entry_, u64(format_.dataOffset) + offset_, want);
        } catch (const std::exception& e) {
            Gear::logCoded("Sound", Gear::Severity::Warning, 9004, "stream %s: %s", entry_.name.c_str(), e.what());
            eof_ = true;
            return false;
        }

        const size_t samples = bytes.size() / sizeof(i16);
        for (size_t i = 0; i < samples; i++) {
            i16 s;
            std::memcpy(&s, &bytes[i * 2], 2);
            ring_[(w + i) & (kRingSamples - 1)] = s;
        }

        written_.store(w + samples, std::memory_order_release);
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
    auto loc = lib_.find(waveKey);
    if (!loc) return nullptr;
    const bool stream =
        loc->archive->path().filename().string().rfind("SndStream_", 0) == 0 || format.dataSize > kStreamAboveBytes;
    std::unique_lock<std::mutex> lock(mutex_);

    if (stream) {
        streams_.erase(std::remove_if(streams_.begin(), streams_.end(), [](const auto& w) { return w.expired(); }),
                       streams_.end());

        // SND_MaxStream[PC] sizes the exe's read-request queue (twice the streams, at most 100: 0x5D4790), not a limit on
        // the streams: a request past it makes the queue grow (0x5D24A0 -> 0x5D20E0), so every stream plays
        auto s = std::make_shared<StreamSource>(*loc->archive, *loc->entry, format, loop, wake_);
        streams_.push_back(s);
        lock.unlock();
        wake_->release();

        return s;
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
    return size_t(std::count_if(streams_.begin(), streams_.end(), [](const auto& w) { return !w.expired(); }));
}

bool Streamer::work() {
    bool did = false;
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
            const WaveFormat& f = pcm.format;
            if (u64(f.dataOffset) + f.dataSize > bytes->size()) throw Gear::LoadError("truncated wave");
            pcm.samples.resize(f.dataSize / sizeof(i16));
            std::memcpy(pcm.samples.data(), bytes->data() + f.dataOffset, pcm.samples.size() * sizeof(i16));
            pcm.loaded.store(true, std::memory_order_release);
        } catch (const std::exception& e) {
            Gear::logCoded("Sound", Gear::Severity::Warning, 9005, "wave $k%08X (%s): %s", job.first,
                           lib_.nameOf(job.first).c_str(), e.what());
            pcm.failed = true;
        }

        did = true;
    }

    std::vector<std::shared_ptr<StreamSource>> active;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto& w : streams_) {
            if (auto s = w.lock()) active.push_back(std::move(s));
        }
    }

    for (auto& s : active) did |= s->refill();
    return did;
}

void Streamer::flush() {
    for (int i = 0; i < 100000 && work(); i++) {}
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
