#pragma once

#include "Abi/Display.h"
#include "Gear/Core/Types.h"

// The engine's lynutils::DisplayInterface (Abi/Display.h): the views' display fields (Camera/View.h).
// [I] What the renderer then does with them (the exe's render loop over its displays, 0x480830,
// the GamePad's buffer 0x4772B0, the PC window) is the renderer's trace; windowView() stands in for
// it (docs/deviations.md T82).
namespace LyN::Camera {

class DisplayInterface final : public lynutils::DisplayInterface {
public:
    void viewDisplaySet(u32 view, u32 value, u32 mask) override;   // 0x6D8FE0
    void viewDisplay2Set(u32 view, u32 value, u32 mask) override;  // 0x6D9030
    void viewDisplayOnSet(u32 view, bool on) override;             // 0x6D8F80
    void quit() override { quitRequested_ = true; }                 // 0x6D8DD0
    f32 gammaMinGet() const override { return 0.5f; }
    f32 gammaMaxGet() const override { return 2.0f; }
    void gammaSet(f32 gamma) override { gamma_ = gamma; }
    std::vector<std::pair<u32, u32>> displayModesGet() const override { return modes_; }
    void presentationSet(u32 width, u32 height, bool fullscreen, bool vsync) override {
        width_ = width;
        height_ = height;
        fullscreen_ = fullscreen;
        vsync_ = vsync;
        presentationDirty_ = true;
    }

    void modesSet(std::vector<std::pair<u32, u32>> modes) { modes_ = std::move(modes); }
    f32 gamma() const { return gamma_; }
    bool presentationTake(u32& width, u32& height, bool& fullscreen, bool& vsync) {
        if (!presentationDirty_) return false;
        presentationDirty_ = false;
        width = width_;
        height = height_;
        fullscreen = fullscreen_;
        vsync = vsync_;

        return true;
    }

    bool quitRequested() const { return quitRequested_; }

private:
    bool quitRequested_ = false;
    f32 gamma_ = 1.4f;
    std::vector<std::pair<u32, u32>> modes_;
    u32 width_ = 1280, height_ = 720;
    bool fullscreen_ = false, vsync_ = true, presentationDirty_ = false;
};

// [I] The view the PC window shows: the first view (by index) the views manager sends to the TV
// (+0x16C's 0x100, the unassigned views' every display, −1, excepted) with a camera; view 0 when
// there's none (before the manager's first layout). A stand-in until the renderer's trace of the
// exe's PC composition (docs/deviations.md T82)
size_t windowView();

}  // namespace LyN::Camera
