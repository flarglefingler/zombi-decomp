#pragma once

#include <array>
#include <memory>

#include "Abi/BootEnvironment.h"
#include "BigFile/Archive.h"
#include "Bink/BinkPlayer.h"

// BootEnvironment (header): Implementation.
// Folded together in wave 5 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   implementation.h                   Implementation
//   boot_sequence.h                    (no class of its own)

namespace LyN::BootEnvironment {

class BootSequence;

// The exe's bootEnvironment::Implementation (vtable 0xC8F780, named by the string at
// 0xD11028), the gamecode's bootEnvironment::Interface: it makes the BootSequence (vt+0x28,
// 0xB95AC0 -> 0xBC1B20; BootEnvironment/BootEnvironment.h) and answers the gamecode's user wait.
class Implementation final : public ::bootEnvironment::Interface {
public:
    // vt+0x38 (0xB95950), which the user wait (0x1019D2B0) asks: true while the sequence has no
    // player (+0xC) or its table's current entry is the handoff (0xBC1ED0: type 4)
    bool sequenceReady() const override;

    // The BootSequence: the viewer's retail boot sets it; none for a boot without the logos
    // (the headless mode, a given state)
    void sequenceSet(const BootSequence* sequence) { sequence_ = sequence; }

private:
    const BootSequence* sequence_ = nullptr;
};

}  // namespace LyN::BootEnvironment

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

namespace LyN::BootEnvironment {}  // namespace LyN::BootEnvironment
