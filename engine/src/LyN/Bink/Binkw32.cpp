#include "Bink/Binkw32.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <stdexcept>

namespace LyN::Bink {

// The sound track's PCM as the mixer reads it
class Bink::AudioSource final : public LyN::Sound::Source {
public:
    AudioSource(u32 rate, u32 channels) : rate_(rate), channels_(channels) {}
    u32 channels() const override { return channels_; }
    u32 sampleRate() const override { return rate_; }
    bool ready() const override {
        std::lock_guard lock(mutex_);
        return !chunks_.empty() || end_;
    }

    u32 read(i16* dst, u32 frames) override {
        std::lock_guard lock(mutex_);
        u32 copied = 0;
        while (copied < frames && !chunks_.empty()) {
            AudioChunk& chunk = chunks_.front();
            const u32 available = u32(chunk.samples.size() / channels_ - offset_);
            const u32 count = std::min(frames - copied, available);

            std::memcpy(dst + size_t(copied) * channels_, chunk.samples.data() + size_t(offset_) * channels_,
                        size_t(count) * channels_ * sizeof(i16));
            copied += count;
            offset_ += count;
            if (offset_ == chunk.samples.size() / channels_) {
                chunks_.pop_front();
                offset_ = 0;
            }
        }

        return copied;
    }

    bool ended() const override {
        std::lock_guard lock(mutex_);
        return end_ && chunks_.empty();
    }

    void append(std::vector<AudioChunk> chunks) {
        std::lock_guard lock(mutex_);
        for (AudioChunk& chunk : chunks) {
            if (chunk.sampleRate != rate_ || chunk.channels != channels_)
                throw std::runtime_error("Bink audio: track format changed");
            chunks_.push_back(std::move(chunk));
        }
    }

    void finish() {
        std::lock_guard lock(mutex_);
        end_ = true;
    }

private:
    u32 rate_ = 0, channels_ = 0;
    mutable std::mutex mutex_;
    std::deque<AudioChunk> chunks_;
    size_t offset_ = 0;
    bool end_ = false;
};

namespace {

void feedAudio(Bink& bink) {
    if (bink.audio)
        bink.audio->append(bink.stream->takeAudio());
    else
        bink.stream->takeAudio();
}

// No frame after the current one: the decoder reached the end and every frame was shown
bool lastFrame(const Bink& bink) { return bink.endSeen && bink.decoded.empty(); }

bool nextFrameDue(const Bink& bink) {
    return !bink.decoded.empty() && bink.decoded.front().time <= bink.time + 0.00001;
}

}  // namespace

std::unique_ptr<Bink> BinkOpen(const LyN::BigFile::Library& library, u32 key, LyN::Sound::Mixer* mixer) {
    auto encoded = library.read(key);
    if (!encoded) throw std::runtime_error("BinkOpen: clip is absent from the user's Data folder");
    auto bink = std::make_unique<Bink>();
    bink->stream = std::make_unique<Stream>(std::move(*encoded));
    bink->Width = bink->stream->width();
    bink->Height = bink->stream->height();
    bink->mixer = mixer;
    if (mixer && bink->stream->audioChannels()) {
        bink->audio =
            std::make_shared<Bink::AudioSource>(bink->stream->audioSampleRate(), bink->stream->audioChannels());
        bink->voice = mixer->play(bink->audio, 1.0f, 1.0f);
    }

    return bink;
}

void BinkClose(Bink& bink) {
    if (bink.voice) {
        bink.mixer->stop(bink.voice);
        bink.voice = 0;
    }

    bink.audio.reset();
    bink.stream.reset();
    bink.decoded.clear();
    bink.current.reset();
}

void binkAdvance(Bink& bink, double dt) {
    bink.time += std::max(0.0, dt);

    // [I] This host queues a quarter-second ahead to keep the audio thread fed without
    // changing the time at which a decoded frame becomes visible (T111).
    while (!bink.endSeen && (bink.decoded.empty() || bink.decoded.back().time < bink.time + 0.25)) {
        Frame next;
        if (!bink.stream->nextFrame(next)) {
            bink.endSeen = true;
            bink.Frames = bink.decodedCount;
            feedAudio(bink);
            if (bink.audio) bink.audio->finish();

            break;
        }

        feedAudio(bink);
        bink.decoded.push_back(std::move(next));
        ++bink.decodedCount;
    }
}

void BinkSetWillLoop(Bink& bink, bool loop) { bink.willLoop = loop; }

void BinkDoFrame(Bink& bink) {
    if (bink.decoded.empty()) return;
    bink.current = std::make_unique<Frame>(std::move(bink.decoded.front()));
    bink.decoded.pop_front();
}

void BinkNextFrame(Bink& bink) { ++bink.FrameNum; }

bool BinkWait(const Bink& bink) {
    // A frame's time is its stream timestamp, the last one's end the clip's duration
    return lastFrame(bink) ? bink.time < bink.stream->duration() : !nextFrameDue(bink);
}

bool BinkShouldSkip(const Bink& bink) { return !lastFrame(bink) && nextFrameDue(bink); }

void BinkPause(Bink& bink, bool pause) {
    if (bink.voice) bink.mixer->setPaused(bink.voice, pause);
}

}  // namespace LyN::Bink
