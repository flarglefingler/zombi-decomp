#pragma once

// FrameSubmission: what the host hands the renderer for one frame (backend-neutral plain data; Metal reads it in
// Render/Metal/Renderer.mm, a second backend would read it the same way).
//
// The exe's counterpart is the hand-over of 0x63BC00: the CAM views' items (0x63C260, the matrices, rectangles, masks and
// render parameters of each view as they stand), the object changes (0x610AE0) and the render requests, exchanged with
// the render thread in 0x480690 (docs/after-finishing/render-thread.md, 1.3, 1.4, 1.7). Ours is the list of what the host
// set since the last frame: the camera, the size and the display gamma, the run-time items (lights, visuals, particles,
// trails, effects, sprite packs, event videos, projected textures, placements), FIRe's players and the later display
// entries, the render parameters' view, the clock steps, and the capture request. A field set twice before the frame
// keeps its last value; the order the fields (and the clock steps) were last set in is the order the renderer applies them.
//
// Renderer::set* write into the renderer's pending submission and Renderer::encode applies it (Renderer.h); the render
// thread takes the pending submission whole (Renderer::takeSubmission) and its draw applies it.
// Nothing in the original: a tool of the port (the exe's items are structures of the K3D device).

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "Bink/BinkPlayer.h"
#include "Events/EventModifier.h"
#include "Render/FireRecording.h"
#include "Strings/StringSystem.h"
#include "Gear/Math/Math.h"
#include "K3D/EffectModifier.h"
#include "K3D/RenderParamsManager.h"
#include "K3D/Scene.h"
#include "K3D/Textures.h"
#include "K3D/WorldVisuals.h"
#include "Particles/ParticleSystem.h"

namespace LyN::FIRe {
class Player;
}
namespace LyN::K3D {
class SpritePackManager;
}

namespace Host::Render {

// Z-up free camera, matching the game's coordinate system.
struct Camera {
    Gear::Vec3 position;
    f32 yaw = 0;    // radians, around +Z; 0 looks along +X
    f32 pitch = 0;  // radians, positive looks up
    f32 fovY = 1.05f;

    // The vertical field of view the game set for its 16:9 picture, when `fovY` is the one the window's shape draws
    // with (ScreenLayout::cameraFor, the setting "Aspect: Fill", docs/after-finishing/widescreen.md 4.2); 0 when `fovY`
    // is the game's. The item view distances and the LOD measure keep the game's
    f32 gameFovY = 0;
    f32 gameAspect = 0;  // the aspect of the game's picture (the safe area's) with it; 0 with `gameFovY`

    // An explicit orientation instead of yaw and pitch (the faces of an environment light's
    // capture): the camera looks along `look` with `up` up. Unused while `up` is zero.
    Gear::Vec3 look, up;
    f32 aspect = 0;  // 0 uses the render target's aspect

    // A view that fills a rectangle of the target and not all of it (the minimap's picture in picture): its place in
    // the target's clip space, as the exe's projection gives it (LyN::Camera::viewProjection, 0x48C9F0): the
    // projection's clip x and y times `ndcScale`, then moved by `ndcOffset` (in units of w). The defaults leave the
    // projection as `perspective` gives it
    f32 ndcScale[2] = {1, 1};
    f32 ndcOffset[2] = {0, 0};

    Gear::Vec3 forward() const;
    Gear::Vec3 right() const;
    Gear::Mat4 view() const;

    // The perspective projection at `aspect` (the target's, or `this->aspect`), through the rectangle above
    Gear::Mat4 projection(f32 aspect, f32 zNear, f32 zFar) const;
};

// A further display entry the TV shows after view 0's (0x480830 renders the views' entries in order, 0x63BD40: a CAM view
// without flag 0x80 nor 0x800 / 0x1000): its rectangle of the window (CAM_ViewRectSet's x, y, width, height), the FIRe
// players whose screen is its index (0x628900) and its index as STR's viewport (0x517C30's +0x15). With `scene`, its view
// of the level first (the views manager's mode 5: the minimap's picture in picture): its camera, its CAM view's displays
// (+0x16C required, +0x170 excluded, 0x47D820) and its render parameters' view (0x607270 -> 0x6A6940 for its index);
// without (mode 1 gives its masks -1: none passes) its FIRe and STR alone
struct Display {
    f32 rect[4] = {0, 0, 1, 1};
    std::vector<LyN::FIRe::Player*>
        fire;  // the game's players: read on the main thread only (Renderer::takeSubmission)
    std::vector<FireRecording> fireRecorded;  // their draws, as the draw reads them
    u32 strViewport = 0;
    bool scene = false;
    Camera camera;
    u32 required = 0, excluded = 0;
    LyN::K3D::RenderParamsManager::View params;

#ifdef ZD_VR
    // The screen of the scanner, the scope or the pad in the player's hand (docs/after-finishing/vr.md), which this entry's view and players are
    // drawn on in place of a rectangle of the window: at its middle, the axes right, ahead and up, in metres
    struct HandScreen {
        Gear::Mat4 place;
        f32 width = 0, height = 0;
        bool round = false;  // a scope's, with its lines and its mark
        bool map = false;  // the pad's: this entry's view as the minimap's, on the pad's own ground
        bool menu = false;  // or the backpack and the other applications, as wide as io::kPadMenuAcross
        f32 slide = 0;  // how far down those are over the map, 0 to 1, with the tab's middle and which one it is
        std::optional<f32> tab;
        bool tabBack = false;
        LyN::FIRe::Player* tabPlayer = nullptr;  // whose font its word is in: the last of the recordings
        // Of its players this one's root has one clip drawn here alone; the window's 2D layers have the others
        LyN::FIRe::Player* clipPlayer = nullptr;
        std::string clip;
    };
    std::optional<HandScreen> handScreen;
#endif
};

// What the draw reads of a run-time trail (K3D_Trail XMen, 0x543F40 / 0x53B300), as the frame's set call took it: the
// definition, the history's points and alphas, its smoothed edges and its sectors
struct TrailRender {
    LyN::K3D::TrailDef def;
    std::vector<Gear::Vec3> points;
    std::vector<f32> alpha;
    std::vector<LyN::K3D::TrailEdge> edges;  // TrailModifier::smoothedEdges()
    LyN::K3D::SectorList sectors;
};

// What the draw reads of a registered line effect (K3D_Effect type 2, 0x52ECF0): the effect and its sectors
struct EffectRender {
    LyN::K3D::LineEffect effect;
    LyN::K3D::SectorList sectors;
};

// One render parameter block's settings (the RDP modifier's live settings, +0x2C) by its key, as the frame's set call took
// them: the renderer resolves the source blocks from these
struct RenderBlock {
    u32 key = 0;
    LyN::World::RenderSettings settings;
};

struct FrameSubmission {
    // The fields, in the order the renderer applies them
    enum class Field : u8 {
        Fire,
        Displays,
        ViewMasks,
        Gamma,
        LightItems,
        VisualItems,
        RuntimeParticles,
        TrailItems,
        EffectItems,
        SpritePacks,
        EventVideoFrames,
        BootImage,
        TextureProjectors,
        RenderParams,
        ObjectPlacements,
        Advance,  // one frame of the engine clocks, by `dt`
    };

    struct Step {
        Field field;
        f32 dt = 0;  // Advance's
    };

    // What was set, in the order it was last set (the renderer applies the steps in this order)
    std::vector<Step> steps;

    // The camera, the size and the capture request of the frame (Renderer::draw; the sync path passes them to encode):
    // `capturePath` copies the frame's output into that PNG once its command buffer completes (the live window's capture
    // key; PHOTO_Take's request, 0x4776B0, is the exe's)
    Camera camera;
    u32 width = 0, height = 0;
    std::string capturePath;

    // The fields. Each holds a value only when it was set since the last frame
    std::optional<std::vector<Display>> displays;
    std::optional<std::pair<u32, u32>> viewMasks;  // required, excluded
    std::optional<f32> gamma;
    std::optional<std::vector<LyN::K3D::LightItem>> lightItems;
    std::optional<std::vector<LyN::K3D::VisualItem>> visualItems;
    std::optional<std::vector<LyN::Particles::ParticleItem>> runtimeParticles;  // `system` is one of ownedSystems
    std::optional<std::vector<TrailRender>> trailItems;
    std::optional<std::vector<EffectRender>> effectItems;
    std::optional<LyN::K3D::SpritePackManager*> spritePacks;
    std::optional<std::vector<LyN::Events::EventVideoFrame>> eventVideoFrames;  // `frame` is one of ownedFrames
    std::optional<std::pair<u32, f32>> bootImage;  // the texture key, the alpha
    std::optional<std::vector<LyN::K3D::TextureProjector>> textureProjectors;
    std::optional<LyN::K3D::RenderParamsManager::View> renderParams;  // its `source` blocks are left out: renderBlocks
    std::vector<RenderBlock> renderBlocks;  // the view's source blocks' settings
    std::optional<std::vector<LyN::K3D::ObjectPlacement>> objectPlacements;

    // What the frame's draw reads of the game's live state besides the fields above, taken at the hand-over by
    // Renderer::takeSubmission (and by the sync path's encode): FIRe's players' draws (the view's, then each display's, in the
    // order of the lists in force), STR's strings that show, and the render globals
    bool liveTaken = false;  // the four below were taken for this frame (Renderer::Impl::snapshotLive)
    std::vector<FireRecording> fireRecorded;
    std::vector<std::vector<FireRecording>> displayFireRecorded;
    std::vector<LyN::Strings::Entry> stringEntries;
    LyN::K3D::RenderGlobals globals;

    // The copies the items above point to (a frame's own, so the draw reads nothing the next update changes)
    std::vector<std::shared_ptr<const LyN::Particles::ParticleSystem>> ownedSystems;
    std::vector<std::shared_ptr<const LyN::Bink::Frame>> ownedFrames;

    // Puts `field` last in the order (a field set again moves to the end)
    void touch(Field field) {
        if (field != Field::Advance)
            for (size_t i = 0; i < steps.size(); ++i)
                if (steps[i].field == field) {
                    steps.erase(steps.begin() + std::ptrdiff_t(i));
                    break;
                }

        steps.push_back({field, 0});
    }

    void advance(f32 dt) { steps.push_back({Field::Advance, dt}); }

    bool empty() const { return steps.empty(); }
};

}  // namespace Host::Render
