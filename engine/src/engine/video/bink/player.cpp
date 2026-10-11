#include "bink/player.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <stdexcept>

namespace bink {

class Player::AudioSource final : public snd::Source {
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
            if (offset_ == chunk.samples.size() / channels_) { chunks_.pop_front(); offset_ = 0; }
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
    void finish() { std::lock_guard lock(mutex_); end_ = true; }

private:
    u32 rate_ = 0, channels_ = 0;
    mutable std::mutex mutex_;
    std::deque<AudioChunk> chunks_;
    size_t offset_ = 0;
    bool end_ = false;
};

Player::Player(const big::Library& library, u32 bikKey, snd::Mixer* mixer, bool loop)
    : mixer_(mixer), loop_(loop) {
    auto encoded = library.read(bikKey);
    if (!encoded) throw std::runtime_error("BinkOpen: clip is absent from the user's Data folder");
    stream_ = std::make_unique<Stream>(std::move(*encoded));
    if (mixer_ && stream_->audioChannels()) {
        audio_ = std::make_shared<AudioSource>(stream_->audioSampleRate(), stream_->audioChannels());
        voice_ = mixer_->play(audio_, 1.0f, 1.0f);
    }
    update(0.0);
}

Player::~Player() { close(); }

void Player::feedAudio() {
    if (audio_) audio_->append(stream_->takeAudio());
    else stream_->takeAudio();
}

bool Player::update(double dt) {
    if (!stream_ || finished_ || paused_) return false;
    time_ += std::max(0.0, dt);
    if (loop_ && stream_->duration() > 0.0 && time_ >= stream_->duration()) {
        time_ = std::fmod(time_, stream_->duration());
        stream_->seek(0.0);
        future_.clear();
        endSeen_ = false;
        if (audio_) {
            mixer_->stop(voice_);
            audio_ = std::make_shared<AudioSource>(stream_->audioSampleRate(), stream_->audioChannels());
            voice_ = mixer_->play(audio_, 1.0f, 1.0f);
        }
    }
    // The PC's BinkWait (0x6AF890/0x6AFA10) holds each frame until its due time.
    // [I] This host queues a quarter-second ahead to keep the audio thread fed without
    // changing the time at which a decoded frame becomes visible (T111).
    while (!endSeen_ && (future_.empty() || future_.back().time < time_ + 0.25)) {
        Frame next;
        if (!stream_->nextFrame(next)) {
            endSeen_ = true;
            feedAudio();
            if (audio_) audio_->finish();
            break;
        }
        feedAudio();
        future_.push_back(std::move(next));
    }
    bool changed = false;
    while (!future_.empty() && future_.front().time <= time_ + 0.00001) {
        current_ = std::make_unique<Frame>(std::move(future_.front()));
        future_.pop_front();
        changed = true;
    }
    if (endSeen_ && future_.empty() && time_ >= stream_->duration()) finished_ = true;
    return changed;
}

void Player::pause(bool value) {
    paused_ = value;
    if (voice_) mixer_->setPaused(voice_, value);  // BinkPause: 0x6AF270
}

void Player::close() {
    if (voice_) { mixer_->stop(voice_); voice_ = 0; }
    audio_.reset();
    stream_.reset();
    future_.clear();
    current_.reset();
    finished_ = true;
}

}  // namespace bink
