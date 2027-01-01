#pragma once

#include <memory>

#include "Gear/Math/Math.h"
#include "Render/GpuHandle.h"

// EyeOverlay: what the headset view draws over an eye's finished picture: the panel of the 2D layers, the screen in the hand,
// the two controllers and the pointing laser (docs/after-finishing/vr.md). Ours, not the game's.
namespace Host::VR {

// The places are matrices whose axes are right, ahead and up, in metres, in the world of the eyes' cameras
struct OverlayFrame {
    Render::TextureHandle panel;  // premultiplied colours, null for none; it stands across the `ahead` axis
    Gear::Mat4 panelPlace;
    f32 panelWidth = 0, panelHeight = 0;
    // A part of the panel's image, its corner and its size in it, which stands by itself; none without a size
    f32 part[4] = {0, 0, 0, 0};
    bool partShown = false;
    Gear::Mat4 partPlace;
    f32 partWidth = 0, partHeight = 0;
    Render::TextureHandle screen;  // opaque, the one in the hand; null for none
    bool screenRound = false;      // a scope's: a disc
    Gear::Mat4 screenPlace;
    f32 screenWidth = 0, screenHeight = 0;

    struct Controller {
        bool shown = false;
        Gear::Mat4 place;  // the aim's axes at the grip
    } controllers[2];      // left, right

    bool laser = false;
    Gear::Vec3 laserFrom, laserTo;
};

class EyeOverlay {
public:
    // Null when the shaders are missing. Without the controllers' files the rest is drawn
    static std::unique_ptr<EyeOverlay> create(Render::DeviceHandle device);
    ~EyeOverlay();

    // Over `image`, hidden by `sceneDepth` (which it writes over), or by nothing when that is null
    void draw(Render::CommandBufferHandle commands, Render::TextureHandle image, void* sceneDepth,
              const Gear::Mat4& viewProjection, Gear::Vec3 eye, const OverlayFrame& frame);

private:
    struct Impl;
    explicit EyeOverlay(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace Host::VR
