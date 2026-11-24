#pragma once

#include <array>
#include <memory>

#include "Abi/BootEnvironment.h"
#include "BigFile/Archive.h"
#include "Bink/BinkPlayer.h"

// BootEnvironment: the exe's boot environment. Implementation is bootEnvironment::Implementation (vtable
// 0xC8F780), the gamecode's bootEnvironment::Interface: it answers the gamecode's user wait (vt+0x38, 0xB95950)
// and holds the BootSequence (vt+0x28, 0xB95AC0 -> 0xBC1B20). BootSequence is the boot splash table at 0xD920F0
// (the Ubisoft and SR logo videos, then the launch image fading in and out, then the handoff to the front end),
// walked by 0xBC1F10 before rabbids::GameFlow leaves its logo state.
// Was: implementation (the Implementation class), boot_sequence (the BootSequence class).
// Specified by docs/formats/video.md (the Bink videos) and docs/gameplay/flow/campaign.md (the boot flow).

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

    // vt+0x14 and vt+0x18: the territory the boot's /Region: option gave (0x607F40 sets it when the option was given),
    // -1 for none. The PC build runs with none (the exe never receives an option, docs/formats/engine_options.md)
    void territorySet(i32 territory) override { territory_ = territory; }
    i32 territory() const override { return territory_; }

    // The BootSequence: the viewer's retail boot sets it; none for a boot without the logos
    // (the headless mode, a given state)
    void sequenceSet(const BootSequence* sequence) { sequence_ = sequence; }

private:
    const BootSequence* sequence_ = nullptr;
    i32 territory_ = -1;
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

    // The entry types.
    static constexpr u32 kEntryNothing = 0;
    static constexpr u32 kEntryVideo = 1;
    static constexpr u32 kEntryImage = 2;
    static constexpr u32 kEntryHandoff = 4;

    // The entries' keys (0xD920F0): the archive keys of LOGO_UBI_ZOMBIU.bik, SR_Logo_1080p.PC.bik and LaunchScreen.tex.
    static constexpr u32 kUbiLogoVideoKey = 0xD4D00086u;
    static constexpr u32 kSrLogoVideoKey = 0x000001C2u;
    static constexpr u32 kLaunchScreenImageKey = 0xCCC00C00u;

    static constexpr f32 kLaunchScreenSeconds = 5.0f;  // the launch image's duration
    static constexpr f32 kUntilVideoEnds = -1.0f;      // a video entry's duration: until its video ends

    // 0xD920F0: nothing, LOGO_UBI_ZOMBIU.bik, SR_Logo_1080p.PC.bik, LaunchScreen.tex for five
    // seconds, the handoff
    static constexpr std::array<Entry, 5> kTable = {{{kEntryNothing, 0, 0.0f},
                                                     {kEntryVideo, kUbiLogoVideoKey, kUntilVideoEnds},
                                                     {kEntryVideo, kSrLogoVideoKey, kUntilVideoEnds},
                                                     {kEntryImage, kLaunchScreenImageKey, kLaunchScreenSeconds},
                                                     {kEntryHandoff, 0, 0.0f}}};

    // The image's fade: the alpha (0..255) changes by this much on each redraw (+0x18)
    static constexpr int kAlphaStepPerRedraw = 15;
    static constexpr int kAlphaMax = 255;

    BootSequence(const LyN::BigFile::Library& library, LyN::Sound::Mixer* mixer = nullptr);

    // 0xBC1F10's work for `dt` of the host's time
    void update(double dt);

    // The current entry (+0xC)
    size_t entry() const { return entry_; }
    const LyN::Bink::Frame* frame() const { return video_ ? video_->frame() : nullptr; }

    // An image entry's texture and its alpha, none for the others
    u32 imageKey() const { return kTable[entry_].type == kEntryImage ? kTable[entry_].key : 0; }
    float imageAlpha() const { return float(alpha_) / float(kAlphaMax); }

    // 0xBC1ED0: the current entry is the handoff
    bool done() const { return kTable[entry_].type == kEntryHandoff; }

private:
    void next();

    const LyN::BigFile::Library& library_;
    LyN::Sound::Mixer* mixer_ = nullptr;
    std::unique_ptr<LyN::Bink::Player> video_;
    size_t entry_ = 0;
    double entryTime_ = 0;                 // since the entry began (+0x10)
    double imageStepTime_ = 0;             // 0xBC1F10's Sleep(0x21) redraw cadence
    int alpha_ = 0;                        // +0x14
    int alphaStep_ = kAlphaStepPerRedraw;  // +0x18
};

}  // namespace LyN::BootEnvironment
