#pragma once

#include <array>
#include <vector>

#include "core/types.h"

// K3D_RenderParamsManager (constructor 0x6A6690, the K3D context's +0x417C; docs/formats/postprocess.md,
// Timed cross-fades): the render settings' sources and, per view, which source each parameter
// group shows and how far its cross-fade has gone. A world's own render-parameter block
// (rdp::Modifier) registers each frame it's applied (0x747380, in the prepare pass after the
// globals' clear 0x6A6920); the view's update (0x6A6940) picks per group the highest priority and
// starts a timed cross-fade when the group's source changes: over the new source's fade-in when the
// priority rose or held, over the old one's fade-out when it fell. The resolved values and their
// blends are the renderer's (Renderer::setRenderParams).
namespace wor { struct RenderSettings; }

namespace k3d {

class RenderParamsManager {
public:
    static constexpr u32 kGroups = 30;  // groups bit 0..29 (0x3FFFFFFF)

    // A settings block's header as the update reads it: +1 priority, +2 viewports, +0x10 groups,
    // +8 / +0xC the fade-in and fade-out (seconds). `key` is the render-parameter file the renderer
    // resolves the values from; 0 is the engine's defaults.
    struct Block {
        u32 key = 0;
        u8 priority = 0;
        u8 viewports = 0xFF;
        u32 groups = 0;
        f32 fadeIn = 0, fadeOut = 0;
        const wor::RenderSettings* settings = nullptr;  // live settings owned by the RDP modifier (+0x2C)
    };
    // One group's cross-fade in a view (+0xED0 + group * 0xC: the block, the start, the duration).
    // [I] `from` is the block the group showed before: the exe blends from a copy of the view's
    // output taken at the switch (0x6A7C50), the same unless a fade was cut short (deviations.md T165).
    struct Fade {
        u32 from = 0, to = 0;  // render-parameter files (0: the defaults)
        f32 start = 0, duration = 0;
    };
    struct View {
        std::array<Fade, kGroups> fades{};
        std::array<u8, kGroups> priority{};             // +0x1038: each group's highest priority
        std::array<const Block*, kGroups> source{};     // the block each group shows (null: none yet)
        f32 now = 0;           // the clock at the update (DAT_00D93A58)
        bool updated = false;  // an update ran (no session: the renderer's static mix)
    };

    // 0x6A6920: the frame's sources forgotten (+0x4A7C = 0), before the prepare pass registers them again
    void globalsClear() { globals_.clear(); }
    // 0x6A68C0: a block registered (+0x4A78), once a frame (one already in the list isn't added again)
    void globalAdd(const Block* block);
    // 0x6ABC10: a block that goes; a group showing it shows the defaults' block from then on
    void blockForget(const Block* block);
    // 0x6A6940's choice for view `index` (0 the TV's) at `now`: per group the highest priority of the
    // blocks the view sees (the viewports byte, when the block's groups have bit 0); the blocks with
    // it (the defaults first, then in registration order) take the group unless they show it already
    // (a tie: the last one, its fade started again each update). [I] The volumes' composite isn't one
    // of them: the renderer blends it over the result (deviations.md T165).
    void viewUpdate(u32 index, f32 now);
    const View& view(u32 index) const { return views_[index]; }
    // The blocks registered this frame, in order (tools' logs)
    const std::vector<const Block*>& globals() const { return globals_; }

private:
    // +0x4A70 (0x6A8AB0 through 0x489630: fades of 2 s; 0x6A6940 sets its groups to 0x3FFFFFFF and its
    // priority to 0)
    Block defaults_{0, 0, 0xFF, 0x3FFFFFFF, 2.0f, 2.0f};
    std::vector<const Block*> globals_;
    std::array<View, 4> views_{};
};

}  // namespace k3d
