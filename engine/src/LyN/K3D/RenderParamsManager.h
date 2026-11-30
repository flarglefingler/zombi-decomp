#pragma once

#include <algorithm>
#include <array>
#include <memory>
#include <vector>

#include "Gear/Math/Math.h"
#include "Gear/Types.h"

// RenderParamsManager (one class: the file only keeps its name): the engine's K3D_RenderParamsManager, the
// bookkeeping of which render-parameter block each parameter group of a view shows and how far its cross-fade has gone.
// Was: render_params_manager.h / render_params_manager.cpp.
// Docs: docs/formats/postprocess.md (Timed cross-fades, In the engine), docs/engine.md (K3D), docs/deviations.md T165.
//
// K3D_RenderParamsManager (constructor 0x6A6690, the K3D context's +0x417C; docs/formats/postprocess.md,
// Timed cross-fades): the render settings' sources and, per view, which source each parameter
// group shows and how far its cross-fade has gone. A world's own render-parameter block
// (rdp::Modifier) registers each frame it's applied (0x747380, in the prepare pass after the
// globals' clear 0x6A6920); the view's update (0x6A6940) picks per group the highest priority and
// starts a timed cross-fade when the group's source changes: over the new source's fade-in when the
// priority rose or held, over the old one's fade-out when it fell. The resolved values and their
// blends are the renderer's (Renderer::setRenderParams).
//
// The render-parameter volumes' composite (a block per view, +0x770 + view * 0x10C0) is one of those
// sources: the view's update weights the volumes at the view's camera (0x6ACED0), builds the composite's
// header from them (0x6AC490: its groups, its priority, its viewports, each group's coverage at
// +0x24 + g * 4) and registers it in the list after the world blocks (0x6A68C0), so a volume's groups win
// and lose against the world blocks' by priority and cross-fade like theirs.
namespace LyN::K3D {

struct SceneRenderParams;

}  // namespace LyN::K3D

namespace LyN::World {
struct RenderSettings;
}

namespace LyN::K3D {

class RenderParamsManager {
public:
    static constexpr u32 kGroups = 30;  // groups bit 0..29 (0x3FFFFFFF)

    // Every group's bit (bits 0..29): the groups the defaults' block claims (0x6A6940 sets its groups to it)
    static constexpr u32 kAllGroups = 0x3FFFFFFF;

    // A viewports byte that applies to every view (the block's header, +2)
    static constexpr u8 kAllViewports = 0xFF;

    // The views the manager keeps (the TV's is 0)
    static constexpr u32 kViews = 4;

    // The fade of the defaults' block (0x6A8AB0 through 0x489630: fades of 2 s), in and out
    static constexpr f32 kDefaultsFadeSeconds = 2.0f;

    // The composite's key in a Fade (no render-parameter file has it): the renderer takes the group's
    // values from the volumes' shares (View::shared) for it. View 0's composite block (+0x770) is this key, each later
    // view's (+0x770 + view * 0x10C0) the next lower: every later view's list holds the composites of the views
    // updated before it in the frame too (0x6A68C0 at the end of each view's update, the list cleared once a frame by
    // 0x6A6920)
    static constexpr u32 kCompositeKey = 0xFFFFFFFEu;
    static constexpr u32 compositeKey(u32 view) { return kCompositeKey - view; }
    static constexpr bool isComposite(u32 key) { return key <= kCompositeKey && kCompositeKey - key < kViews; }
    static constexpr u32 compositeView(u32 key) { return kCompositeKey - key; }

    // A settings block's header as the update reads it: +1 priority, +2 viewports, +0x10 groups,
    // +8 / +0xC the fade-in and fade-out (seconds). `key` is the render-parameter file the renderer
    // resolves the values from; 0 is the engine's defaults.
    struct Block {
        u32 key = 0;
        u8 priority = 0;
        u8 viewports = kAllViewports;
        u32 groups = 0;
        f32 fadeIn = 0;
        f32 fadeOut = 0;
        const LyN::World::RenderSettings* settings = nullptr;  // live settings owned by the RDP modifier (+0x2C)
    };

    // The composite as one group's cross-fade can name it: which volumes fed the group and their shares (0x6AC490)
    struct Share {
        u8 group = 0;
        u32 volume = 0;  // Volume::index
        f32 share = 0;   // the weight after the layers (0x6ACED0), normalised over the group's volumes
    };

    // What a group's blend starts from: the copy of the view's output the exe takes at the switch (0x6A7C50),
    // kept as how that output came about, so that it doesn't depend on anyone having rendered the frames
    // before: a block (or the composite, with the shares it had), or the earlier blend of such a block
    // over an origin at the factor it had reached (`from` null: the defaults). A cross-fade that had gone all the way
    // is its block alone; one that had shown nothing of its block is its origin.
    struct Origin {
        // the block's render-parameter file (0: the defaults, kCompositeKey: the volumes')
        u32 key = 0;
        std::vector<Share> shares;           // the composite's, for this group, when it was the block
        std::shared_ptr<const Origin> from;  // set: the block faded in over this origin to `b`
        f32 b = 1;
    };

    // One group's cross-fade in a view (+0xED0 + group * 0xC: the block, the start, the duration).
    // `from` is the key of the block the group showed before, for the logs; `origin` the output the blend starts from.
    struct Fade {
        u32 from = 0;  // render-parameter files (0: the defaults; kCompositeKey: the volumes')
        u32 to = 0;
        f32 start = 0;
        f32 duration = 0;
        std::shared_ptr<const Origin> origin;
    };

    // A render-parameter volume (an object's .rdp, component class 40) as 0x6ACED0 reads it: the header,
    // the boxes in the object's scaled space (the object's inverse transform) and `index`, the place of its
    // settings in the scene's list (k3d::Scene::renderParams), which the renderer finds its values by
    struct Volume {
        u32 index = 0;
        u32 key = 0;  // its object
        u8 priority = 0;
        u8 layer = 0;
        u8 viewports = kAllViewports;
        u32 groups = 0;

        // Registered in the list (+0x4A84): its object is applied and its modifier was prepared (0x747380 sets the
        // modifier's +0x4C once), and no apply-off callback has taken it out since (0x747420 -> 0x6ABBB0). Only a
        // registered volume is weighed (0x6ACED0)
        bool active = true;

        // the post-process object's effect mask (+0x518): the bloom and the grade count with theirs on
        u32 effects = 0;
        Gear::Mat4 worldToLocal;
        f32 nearBox[3] = {};
        f32 farBox[3] = {};
    };

    // The composite of one view (0x6AC490's block): its header and, per group, the volumes that feed it
    struct Composite {
        u8 priority = 0;      // +1: the highest of the volumes feeding colours, fog, bloom or the grade
        u8 viewports = kAllViewports;  // +2
        u32 groups = 0;       // +0x10: the groups a volume claims
        std::array<f32, kGroups> strength{};  // +0x24 + g * 4: the group's coverage (the blend's strength)
        std::vector<Share> shares;
    };

    struct View {
        std::array<Fade, kGroups> fades{};
        Composite composite;

        // The composites in the frame's list when this view was updated: the views' before it (as they were left)
        // and its own, `composite`. A group's fade whose block is a composite (isComposite) takes its shares and
        // coverage from the entry of that composite's view
        std::array<Composite, kViews> shared{};
        std::array<u8, kGroups> priority{};             // +0x1038: each group's highest priority
        std::array<const Block*, kGroups> source{};     // the block each group shows (null: none yet)
        f32 now = 0;           // the clock at the update (DAT_00D93A58)
        bool updated = false;  // an update ran (no session: the renderer's static mix)
    };

    // One volume's weight in a group while it's stacked by layer
    struct Stacked {
        u32 tag = 0;  // whatever the caller needs to find the volume again
        u8 layer = 0;
        f32 weight = 0;
    };

    // 0x6A6920: the frame's sources forgotten (+0x4A7C = 0), before the prepare pass registers them again. The views'
    // composites registered into the same list (viewUpdate) go with them
    void globalsClear() {
        globals_.clear();
        frameComposites_.clear();
    }

    // 0x6A68C0: a block registered (+0x4A78), once a frame (one already in the list isn't added again)
    void globalAdd(const Block* block);

    // 0x6ABC10: a block that goes; a group showing it shows the defaults' block from then on
    void blockForget(const Block* block);

    // The level's volumes (the scene's), in place of the last level's. A volume is registered as the exe's would be at
    // the start: its object applies and its block is applied (the first frame's preparation, 0x63B9C0 -> 0x747380:
    // an unapplied object's modifiers aren't prepared, 0x602FE0); a script that applies or unapplies its object then
    // switches it (volumeActiveSet)
    void setVolumes(const std::vector<SceneRenderParams>& renderParams);

    // 0x747420 (the modifier's apply callback, vt+0x9C, with the apply off: 0x6ABBB0 takes the volume out of the
    // list) and 0x747380 (its preparation, which registers it again once its object applies): the volume of object
    // `objectKey` is weighed or not from the next update on
    void volumeActiveSet(u32 objectKey, bool active);

    // 0x6A6940's choice for view `index` (0 the TV's) at `now`, with the view's camera at `camera`: the
    // volumes' composite built (0x6ACED0, 0x6AC490) and registered after the world blocks; per group the
    // highest priority of the blocks the view sees (the viewports byte, when the block's groups have
    // bit 0); the blocks with it (the defaults first, then in registration order) take the group unless
    // they show it already (a tie: the last one, its fade started again each update)
    void viewUpdate(u32 index, f32 now, Gear::Vec3 camera);
    const View& view(u32 index) const { return views_[index]; }

    // How many volumes are in the list and how many of the level's there are (tools' logs)
    size_t activeVolumeCount() const {
        return size_t(
            std::count_if(volumes_.begin(), volumes_.end(), [](const Volume& volume) { return volume.active; }));
    }
    size_t volumeCount() const { return volumes_.size(); }

    // The blocks registered this frame, in order (tools' logs)
    const std::vector<const Block*>& globals() const { return globals_; }

    // 0x6A6940's blend factor of a group's fade at `now`: t * lerp(1, to strength, t), the strengths being 1 but the
    // composite's coverage
    static f32 blendFactor(f32 now, const Fade& fade, f32 toStrength);

    // 0x747600: a volume's weight at `point`: per axis of the object's scaled space 1 inside the inner box
    // falling to 0 at the outer box, the smallest of the three
    static f32 boxWeight(const Gear::Mat4& worldToLocal, const f32 nearBox[3], const f32 farBox[3], Gear::Vec3 point);

    // 0x6ACED0: one group's volumes stacked by layer, highest first, each layer only covering what the
    // layers above left (the order is a stable sort); the weights become shares of their sum and the
    // group's coverage, min(sum, 1), is returned
    static f32 stackByLayer(std::vector<Stacked>& volumes);

private:
    void buildComposite(u32 index, Gear::Vec3 camera);

    // +0x4A70 (0x6A8AB0 through 0x489630: fades of 2 s; 0x6A6940 sets its groups to 0x3FFFFFFF and its
    // priority to 0)
    Block defaults_{0, 0, kAllViewports, kAllGroups, kDefaultsFadeSeconds, kDefaultsFadeSeconds};
    std::vector<const Block*> globals_;

    // The composites of the views updated this frame, in the order they were registered (0x6A68C0 adds a block once)
    std::vector<const Block*> frameComposites_;
    std::vector<Volume> volumes_;

    // Each view's composite block (+0x770 + view * 0x10C0), which the view's list holds by address
    std::array<Block, kViews> compositeBlocks_{};
    std::array<View, kViews> views_{};
};

}  // namespace LyN::K3D
