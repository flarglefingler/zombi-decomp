#include "Sound/SLib/Resources/ChainSource.h"

#include <algorithm>
#include <cstring>

namespace LyN::Sound {

void ChainSource::push(std::shared_ptr<Source> wave, u32 slot) {
    std::lock_guard<std::mutex> lock(mutex_);

    // A file of another format isn't part of the chain: SLib builds the voice from the first file's
    // (0x5CA270) and queues the others' data as it is, so the chain's sets share one
    if (!wave || wave->channels() != channels_) return;
    queue_.push_back({std::move(wave), 0, slot});
}

void ChainSource::pushSilence(u64 frames, u32 slot) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (frames > 0) queue_.push_back({nullptr, frames, slot});
}

void ChainSource::flush() {
    std::lock_guard<std::mutex> lock(mutex_);
    queue_.clear();
}

void ChainSource::cut() {
    std::lock_guard<std::mutex> lock(mutex_);
    queue_.clear();
    playing_ = {};
    has_ = false;
}

void ChainSource::seal() {
    std::lock_guard<std::mutex> lock(mutex_);
    sealed_ = true;
}

size_t ChainSource::queued() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return queue_.size();
}

i32 ChainSource::playingSlot() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (has_) return i32(playing_.slot);
    return queue_.empty() ? -1 : i32(queue_.front().slot);
}

bool ChainSource::ready() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (has_) return playing_.wave ? playing_.wave->ready() : true;
    if (queue_.empty()) return true;  // nothing to wait for: read() ends it or starves
    const Segment& first = queue_.front();

    return first.wave ? first.wave->ready() : true;
}

bool ChainSource::advance() {
    if (queue_.empty()) {
        has_ = false;
        return false;
    }

    playing_ = std::move(queue_.front());
    queue_.pop_front();
    has_ = true;
    return true;
}

u32 ChainSource::read(i16* dst, u32 frames) {
    std::lock_guard<std::mutex> lock(mutex_);
    u32 done = 0;
    while (done < frames) {
        if (!has_ && !advance()) break;  // starved (more is coming) or over (sealed)
        if (!playing_.wave) {
            const u32 n = u32(std::min<u64>(playing_.silence, frames - done));
            std::memset(dst + size_t(done) * channels_, 0, size_t(n) * channels_ * sizeof(i16));
            playing_.silence -= n;
            done += n;
            if (playing_.silence == 0) has_ = false;

            continue;
        }

        const u32 want = frames - done;
        const u32 n = playing_.wave->read(dst + size_t(done) * channels_, want);
        done += n;
        if (n < want) {
            // short of what was asked: the file is over (the next one follows in this very read), or its
            // stream is starved (what's read so far is returned; the mixer asks again)
            if (!playing_.wave->ended()) break;
            has_ = false;
        }
    }

    return done;
}

bool ChainSource::ended() const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!sealed_ || !queue_.empty()) return false;
    if (!has_) return true;
    return playing_.wave ? playing_.wave->ended() : playing_.silence == 0;
}

}  // namespace LyN::Sound
