#include "BootEnvironment/BootEnvironment.h"

#include <algorithm>

// BootEnvironment: the user wait's answer (Implementation::sequenceReady, 0xB95950) and the boot splash table's
// walk (BootSequence, 0xBC1F10): each entry's clock, a video's player, and the launch image's alpha fade.
// Was: implementation (the Implementation class), boot_sequence (the BootSequence class).
// Specified by docs/formats/video.md and docs/gameplay/flow/campaign.md.

namespace LyN::BootEnvironment {

namespace {

// 0xBC1F10, type-2 entry: the alpha changes once per redraw followed by Sleep(0x21): 33 ms.
constexpr double kRedrawStepSeconds = 0.033;

// The alpha turns to fading out once the entry is within a second of its end.
constexpr double kFadeOutSeconds = 1.0;

}  // namespace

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

    const Entry& current = kTable[entry_];
    if (current.type == kEntryVideo) {
        video_ = std::make_unique<LyN::Bink::Player>(library_, current.key, mixer_);  // 0xBC1DD0
    } else if (current.type == kEntryImage) {
        alpha_ = 0;                        // +0x14
        alphaStep_ = kAlphaStepPerRedraw;  // +0x18
        imageStepTime_ = 0;
    }
}

void BootSequence::update(double dt) {
    if (done() || dt <= 0) return;

    entryTime_ += dt;
    const Entry& current = kTable[entry_];

    // 0xBC1E10: an entry with a duration ends after it (strictly), a video's when its player is
    // done (vt+0x1C)
    const bool expired = current.duration >= 0 && entryTime_ > double(current.duration);
    if (video_) {
        video_->update(dt);  // 0x6AF890: frame wait, copy and audio routing
        if (expired || video_->finished()) next();
        return;
    }

    // 0xBC1F10, type-2 entry: the alpha changes by 15 on each draw followed by Sleep(0x21), and
    // turns to -15 once the entry is within a second of its end. Keep that cadence independent
    // of the host's display rate. [I, T114] The image's UV orientation and its fit outside 16:9
    // are the renderer's (Render/Metal/video.mm).
    if (entryTime_ > double(current.duration) - kFadeOutSeconds) alphaStep_ = -kAlphaStepPerRedraw;
    imageStepTime_ += dt;
    while (imageStepTime_ >= kRedrawStepSeconds) {
        imageStepTime_ -= kRedrawStepSeconds;
        alpha_ = std::clamp(alpha_ + alphaStep_, 0, kAlphaMax);
        if (alpha_ == 0 || alpha_ == kAlphaMax) alphaStep_ = 0;
    }

    if (expired) next();
}

}  // namespace LyN::BootEnvironment
