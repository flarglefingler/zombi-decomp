#pragma once

#include <vector>

#include "FIRe/Interface.h"
#include "Gear/Types.h"

namespace LyN::FIRe {
class Player;
}

namespace Host::Render {

// FireRecording: one FIRe player's draw as the calls it made on the render device (LyN::FIRe::RenderDevice), kept to be
// replayed on the renderer's own device (backend-neutral; Render/Metal/UserInterface.cpp's FirePass is the Metal one).
//
// The exe's FIRe draw (0x62A6D0, called from 0x4C1050 in the render thread's draw) walks the player's display list and
// calls K3D's device (vtable 0xC6BC58); the host's draw runs on the render thread while the game's update goes on with the
// next frame, and the update changes the players (the HUD's movie clips, the menus'). The host therefore walks the player
// at the hand-over, on the main thread, into this recording, and the draw replays it: the replay is the same calls in the
// same order with the same data, so the frame is the one the walk would have drawn (docs/after-finishing/render-thread.md
// 2.2, 7.1 step 3). Nothing in the original.
class FireRecording : public LyN::FIRe::RenderDevice {
public:
    // The player's draw for a display of this size (the render device's, 0x4C1620), recorded; `player` is read here only
    static FireRecording record(LyN::FIRe::Player& player, u32 displayWidth, u32 displayHeight);

    // The same calls, in order, on `device`
    void replay(LyN::FIRe::RenderDevice& device) const;

    // What the draw reads of the player besides its calls: its flags (the smooth-all bit) and its movie's stage
    u32 playerFlags() const { return flags_; }
    const LyN::FIRe::Rect& stage() const { return stage_; }

    // LyN::FIRe::RenderDevice: the recording side
    void displaySize(u32& width, u32& height) const override {
        width = displayWidth_;
        height = displayHeight_;
    }

    void beginDisplay() override { calls_.emplace_back(Call::Kind::BeginDisplay); }
    void endDisplay() override { calls_.emplace_back(Call::Kind::EndDisplay); }
    void drawTriangles(const LyN::FIRe::DrawState& state, LyN::FIRe::VertexFormat format, const void* vertices,
                       u32 count) override;
    void beginSubmitMask() override { calls_.emplace_back(Call::Kind::BeginSubmitMask); }
    void nextNestedMask() override { calls_.emplace_back(Call::Kind::NextNestedMask); }
    void endSubmitMask() override { calls_.emplace_back(Call::Kind::EndSubmitMask); }
    void disableMask() override { calls_.emplace_back(Call::Kind::DisableMask); }

private:
    struct Call {
        enum class Kind : u8 {
            BeginDisplay,
            EndDisplay,
            Draw,
            BeginSubmitMask,
            NextNestedMask,
            EndSubmitMask,
            DisableMask
        };
        explicit Call(Kind callKind) : kind(callKind) {}

        Kind kind;
        LyN::FIRe::DrawState state;  // Draw: its `ramp` is not used, `ramp` below is
        LyN::FIRe::VertexFormat format = LyN::FIRe::VertexFormat::XY;
        size_t offset = 0;  // into vertices_
        u32 count = 0;
        i32 ramp = -1;  // into ramps_, -1: none
    };

    std::vector<Call> calls_;
    std::vector<u8> vertices_;
    std::vector<LyN::FIRe::GradientRamp> ramps_;  // the gradient ramps the draws used (the player owns the originals)
    u32 displayWidth_ = 0, displayHeight_ = 0;
    u32 flags_ = 0;
    LyN::FIRe::Rect stage_{};
};

}  // namespace Host::Render
