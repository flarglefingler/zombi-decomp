#include "BootEnvironment/BootEnvironment.h"

#include <algorithm>

// BootEnvironment (source): see the parts below.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   implementation.cpp                 (no class of its own)
//   boot_sequence.cpp                  (no class of its own)

namespace LyN::BootEnvironment {

bool Implementation::sequenceReady() const {
    // 0xB95950: no player, or 0xBC1ED0 (the current entry's type is 4)
    return !sequence_ || sequence_->done();
}

BootSequence::BootSequence(const LyN::BigFile::Library& library, LyN::Sound::Mixer* mixer)
    : library_(library), mixer_(mixer) {
    // Entry 0 (type 0, no duration) ends at once (0xBC1E10), and 0xBC1F10 opens entry 1's video
    next();
}

void BootSequence::next() {
    // 0xBC1F10's step to the next entry (+0xC), its clock restarted (+0x10)
    video_.reset();
    entryTime_ = 0;
    ++entry_;
    const Entry& e = kTable[entry_];
    if (e.type == 1) {
        video_ = std::make_unique<LyN::Bink::Player>(library_, e.key, mixer_);  // 0xBC1DD0
    } else if (e.type == 2) {
        alpha_ = 0;  // +0x14
        alphaStep_ = 15;  // +0x18
        imageStepTime_ = 0;
    }
}

void BootSequence::update(double dt) {
    if (done() || dt <= 0) return;
    entryTime_ += dt;
    const Entry& e = kTable[entry_];

    // 0xBC1E10: an entry with a duration ends after it (strictly), a video's when its player is
    // done (vt+0x1C)
    const bool expired = e.duration >= 0 && entryTime_ > double(e.duration);
    if (video_) {
        video_->update(dt);  // 0x6AF890: frame wait, copy and audio routing
        if (expired || video_->finished()) next();
        return;
    }

    // 0xBC1F10, type-2 entry: the alpha changes by 15 on each draw followed by Sleep(0x21), and
    // turns to -15 once the entry is within a second of its end. Keep that cadence independent
    // of the host's display rate. [I, T114] The image's UV orientation and its fit outside 16:9
    // are the renderer's (Render/Metal/video.mm).
    if (entryTime_ > double(e.duration) - 1.0) alphaStep_ = -15;
    imageStepTime_ += dt;
    constexpr double kStep = 0.033;
    while (imageStepTime_ >= kStep) {
        imageStepTime_ -= kStep;
        alpha_ = std::clamp(alpha_ + alphaStep_, 0, 255);
        if (alpha_ == 0 || alpha_ == 255) alphaStep_ = 0;
    }

    if (expired) next();
}

}  // namespace LyN::BootEnvironment
