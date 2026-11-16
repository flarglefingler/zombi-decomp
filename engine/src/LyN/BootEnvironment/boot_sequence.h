#pragma once

#include <array>
#include <memory>

#include "BigFile/Archive.h"
#include "Bink/BinkPlayer.h"

namespace LyN::Sound {
class Mixer;
}

// The exe's BootSequence ("BootSequence", made by 0xBC1B20 for bootEnvironment::Implementation's
// vt+0x28, 0xB95AC0): the boot splash table at 0xD920F0, which 0xBC1F10 walks before
// rabbids::GameFlow leaves its logo state: its Bink videos, then the launch image fading in and out,
// up to the handoff entry. The table is the exe's own, not an EVE list, so it has its own players.
namespace LyN::BootEnvironment {

class BootSequence {
public:
    // A table entry (0x14 bytes): its type (0 nothing, 1 a Bink video, 2 an image, 4 the
    // handoff), its key, and how long it lasts (seconds; negative: until its video ends). The
    // entry's player (+8) and texture (+0xC) are the sequence's here.
    struct Entry {
        u32 type = 0;
        u32 key = 0;
        f32 duration = 0;
    };

    // 0xD920F0: nothing, LOGO_UBI_ZOMBIU.bik, SR_Logo_1080p.PC.bik, LaunchScreen.tex for five
    // seconds, the handoff
    static constexpr std::array<Entry, 5> kTable = {
        {{0, 0, 0.0f}, {1, 0xD4D00086u, -1.0f}, {1, 0x000001C2u, -1.0f}, {2, 0xCCC00C00u, 5.0f}, {4, 0, 0.0f}}};

    BootSequence(const LyN::BigFile::Library& library, LyN::Sound::Mixer* mixer = nullptr);

    // 0xBC1F10's work for `dt` of the host's time
    void update(double dt);

    // The current entry (+0xC)
    size_t entry() const { return entry_; }
    const LyN::Bink::Frame* frame() const { return video_ ? video_->frame() : nullptr; }

    // An image entry's texture and its alpha, none for the others
    u32 imageKey() const { return kTable[entry_].type == 2 ? kTable[entry_].key : 0; }
    float imageAlpha() const { return float(alpha_) / 255.0f; }

    // 0xBC1ED0: the current entry is the handoff
    bool done() const { return kTable[entry_].type == 4; }

private:
    void next();

    const LyN::BigFile::Library& library_;
    LyN::Sound::Mixer* mixer_ = nullptr;
    std::unique_ptr<LyN::Bink::Player> video_;
    size_t entry_ = 0;
    double entryTime_ = 0;      // since the entry began (+0x10)
    double imageStepTime_ = 0;  // 0xBC1F10's Sleep(0x21) redraw cadence
    int alpha_ = 0;             // +0x14
    int alphaStep_ = 15;        // +0x18
};

}  // namespace LyN::BootEnvironment
