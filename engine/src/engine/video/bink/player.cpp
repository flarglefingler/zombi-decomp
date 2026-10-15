#include "bink/player.h"

#include <algorithm>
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

Player::Player(const big::Library& library, u32 bikKey, snd::Mixer* mixer, u32 flags)
    : mixer_(mixer), flags_(flags) {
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
    // 0x6AF890's passes, which its thread runs back to back: BinkSetWillLoop(flags & 0x40) and
    // BinkDoFrame; frames it's already late for are skipped (BinkShouldSkip: BinkNextFrame,
    // BinkDoFrame); BinkWait then holds the shown frame until the next one's time; at the last
    // frame (FrameNum == Frames) that ends the worker, else BinkNextFrame for the next pass.
    // A frame's time is its stream timestamp, the last one's end the clip's duration.
    willLoop_ = (flags_ & 0x40) != 0;
    bool changed = false;
    u32 advanced = 0;
    for (;;) {
        const bool last = frameNum_ && endSeen_ && future_.empty();
        const bool due = last ? time_ >= stream_->duration()
                              : !future_.empty() && future_.front().time <= time_ + 0.00001;
        if (!due) break;  // BinkWait: too early, the thread sleeps
        if (last) {
            finished_ = true;  // FrameNum == Frames: 0x6AF890 returns 0
            break;
        }
        current_ = std::make_unique<Frame>(std::move(future_.front()));  // BinkNextFrame, BinkDoFrame
        future_.pop_front();
        ++frameNum_;
        ++advanced;
        changed = true;
    }
    if (advanced > 1) skipped_ += advanced - 1;  // the frames passed over were never shown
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
