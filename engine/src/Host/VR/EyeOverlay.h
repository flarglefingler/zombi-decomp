#pragma once

#include <memory>

#import <Metal/Metal.h>

#include "Gear/Math/Math.h"

// EyeOverlay: what the headset view draws over an eye's finished picture: the panel of the 2D layers, the scanner's screen,
// the two controllers and the pointing laser (docs/after-finishing/vr.md). Ours, not the game's.
namespace Host::VR {

// The places are matrices whose axes are right, ahead and up, in metres, in the world of the eyes' cameras
struct OverlayFrame {
    id<MTLTexture> panel;  // premultiplied colours, null for none; it stands across the `ahead` axis
    Gear::Mat4 panelPlace;
    f32 panelWidth = 0, panelHeight = 0;
    id<MTLTexture> screen;  // opaque, the one in the hand; null for none
    bool screenRound = false;  // a scope's: a disc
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
    // Null when the shaders do not build. Without the controllers' files the rest is drawn
    static std::unique_ptr<EyeOverlay> create(id<MTLDevice> device);
    ~EyeOverlay();

    // Over `color`, hidden by `depth` (the scene's, which it writes over), or by nothing when that is null
    void draw(id<MTLCommandBuffer> commandBuffer, id<MTLTexture> color, id<MTLTexture> depth,
              const Gear::Mat4& viewProjection, Gear::Vec3 eye, const OverlayFrame& frame);

private:
    struct Impl;
    explicit EyeOverlay(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

}  // namespace Host::VR
