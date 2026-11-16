#include "Bink/BinkPlayer.h"

namespace LyN::Bink {

Player::Player(const LyN::BigFile::Library& library, u32 bikKey, LyN::Sound::Mixer* mixer, u32 flags)
    : bink_(BinkOpen(library, bikKey, mixer)), flags_(flags) {
    update(0.0);
}

Player::~Player() { close(); }

void Player::pass() {
    // 0x6AF890's pass: BinkSetWillLoop(flags & 0x40) and BinkDoFrame; the frames it's already late
    // for are skipped (BinkShouldSkip: BinkNextFrame, BinkDoFrame)
    BinkSetWillLoop(*bink_, (flags_ & 0x40) != 0);
    BinkDoFrame(*bink_);
    while (BinkShouldSkip(*bink_)) {
        BinkNextFrame(*bink_);
        BinkDoFrame(*bink_);
        ++skipped_;  // the frame passed over was never shown
    }
}

bool Player::update(double dt) {
    if (!bink_->stream || finished_ || paused_) return false;
    binkAdvance(*bink_, dt);
    bool changed = false;
    if (!started_) {
        started_ = true;
        pass();
        changed = true;
    }

    // The thread runs the passes back to back: BinkWait holds the shown frame until the next
    // one's time (here: until a later update); at the last frame (FrameNum == Frames) the worker
    // returns 0, else BinkNextFrame and the next pass
    while (!BinkWait(*bink_)) {
        if (bink_->FrameNum == bink_->Frames) {
            finished_ = true;
            break;
        }

        BinkNextFrame(*bink_);
        pass();
        changed = true;
    }

    return changed;
}

void Player::pause(bool value) {
    paused_ = value;
    BinkPause(*bink_, value);  // 0x6AF270
}

void Player::close() {
    BinkClose(*bink_);
    finished_ = true;
}

}  // namespace LyN::Bink
