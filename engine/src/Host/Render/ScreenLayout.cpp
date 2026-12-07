#include "Render/ScreenLayout.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstring>
#include <string>

#include "Render/FrameSubmission.h"

// ScreenLayout (ScreenLayout.h): the real viewport, the safe area and what Fill does with them.
// Specified by docs/after-finishing/widescreen.md (3, 4).

namespace Host::Render {

namespace {

// The mode: the build's default (Fill unless built with ZD_ASPECT_DEFAULT=letterbox) until the start-up or the console sets it
std::atomic<u8> g_aspectMode{u8(kDefaultAspectMode)};

// A rectangle whose centre is within this part of the safe area's edge belongs to that edge (the picture in picture,
// (0.68, 0.68, 0.28, 0.28), sits in the bottom right corner); one that spans the area is not moved
constexpr f32 kEdgeShare = 1.0f / 3.0f;
constexpr f32 kSpansAreaShare = 0.9f;

}  // namespace

AspectMode aspectMode() { return AspectMode(g_aspectMode.load(std::memory_order_relaxed)); }

void aspectModeSet(AspectMode mode) { g_aspectMode.store(u8(mode), std::memory_order_relaxed); }

bool aspectModeParse(const char* text, AspectMode& mode) {
    if (!text) return false;

    std::string word;
    for (const char* c = text; *c; ++c) word += char(std::tolower(static_cast<unsigned char>(*c)));
    if (word == "letterbox" || word == "classic") {
        mode = AspectMode::Letterbox;
        return true;
    }

    if (word == "fill") {
        mode = AspectMode::Fill;
        return true;
    }

    return false;
}

const char* aspectModeName(AspectMode mode) { return mode == AspectMode::Fill ? "fill" : "letterbox"; }

ScreenLayout screenLayout(u32 ratio, u32 windowWidth, u32 windowHeight) {
    ScreenLayout layout;
    layout.windowWidth = windowWidth;
    layout.windowHeight = windowHeight;
    layout.safe = LyN::K3D::displayViewport(ratio, windowWidth, windowHeight);

    // A degenerate viewport (a zero-sized window) is the window
    if (layout.safe.width == 0 || layout.safe.height == 0) layout.safe = {0, 0, windowWidth, windowHeight};

    layout.fill = aspectMode() == AspectMode::Fill;

    return layout;
}

EdgeMargins ScreenLayout::margins() const {
    EdgeMargins margins;
    if (!fill) return margins;

    margins.left = f32(safe.x);
    margins.top = f32(safe.y);
    margins.right = f32(windowWidth) - f32(safe.x) - f32(safe.width);
    margins.bottom = f32(windowHeight) - f32(safe.y) - f32(safe.height);

    return margins;
}

void ScreenLayout::safeFractions(f32 out[4]) const {
    const f32 width = f32(std::max(windowWidth, 1u));
    const f32 height = f32(std::max(windowHeight, 1u));

    out[0] = f32(safe.x) / width;
    out[1] = f32(safe.y) / height;
    out[2] = f32(safe.width) / width;
    out[3] = f32(safe.height) / height;
}

void ScreenLayout::mapRect(const f32 rect[4], f32 out[4]) const {
    f32 safeRect[4];
    safeFractions(safeRect);

    out[0] = safeRect[0] + rect[0] * safeRect[2];
    out[1] = safeRect[1] + rect[1] * safeRect[3];
    out[2] = rect[2] * safeRect[2];
    out[3] = rect[3] * safeRect[3];
    if (!fill) return;

    // The corner the rectangle is in keeps its distance to the window's edge
    const EdgeMargins edge = margins();
    const f32 width = f32(std::max(windowWidth, 1u));
    const f32 height = f32(std::max(windowHeight, 1u));
    const f32 centreX = rect[0] + rect[2] * 0.5f;
    const f32 centreY = rect[1] + rect[3] * 0.5f;

    if (rect[2] < kSpansAreaShare) {
        if (centreX < kEdgeShare) out[0] -= edge.left / width;
        if (centreX > 1.0f - kEdgeShare) out[0] += edge.right / width;
    }

    if (rect[3] < kSpansAreaShare) {
        if (centreY < kEdgeShare) out[1] -= edge.top / height;
        if (centreY > 1.0f - kEdgeShare) out[1] += edge.bottom / height;
    }
}

f32 ScreenLayout::fovY(f32 gameFovY) const {
    if (!fill || safe.height == 0 || windowHeight == safe.height) return gameFovY;

    // tan(fovY' / 2) = tan(fovY / 2) x H / Hs: the safe area keeps the retail picture, the rest extends it
    const f32 scale = f32(windowHeight) / f32(safe.height);

    return 2.0f * std::atan(std::tan(gameFovY * 0.5f) * scale);
}

Camera ScreenLayout::cameraFor(const Camera& game) const {
    Camera camera = game;
    if (game.gameFovY <= 0) camera.gameFovY = game.fovY;
    if (fill) {
        camera.fovY = fovY(camera.gameFovY);
        if (extended()) camera.gameAspect = f32(safe.width) / f32(std::max(safe.height, 1u));
    }

    return camera;
}

bool ScreenLayout::worldToWindow(const Camera& game, Gear::Vec3 world, f32& pixelX, f32& pixelY) const {
    const Camera camera = cameraFor(game);
    const f32 aspect = f32(windowWidth) / f32(std::max(windowHeight, 1u));
    const Gear::Mat4 viewProjection = camera.projection(aspect, 0.1f, 1000.0f) * camera.view();

    // Gear::Mat4 is column-major with column vectors: clip = M x (point, 1)
    f32 clip[4];
    const f32 point[4] = {world.x, world.y, world.z, 1.0f};
    for (int row = 0; row < 4; ++row) {
        clip[row] = 0;
        for (int column = 0; column < 4; ++column) clip[row] += viewProjection.at(row, column) * point[column];
    }

    if (clip[3] <= 0.0f) return false;

    pixelX = (clip[0] / clip[3] * 0.5f + 0.5f) * f32(windowWidth);
    pixelY = (0.5f - clip[1] / clip[3] * 0.5f) * f32(windowHeight);

    return true;
}

void ScreenLayout::windowToSafe(f32 pixelX, f32 pixelY, f32& fractionX, f32& fractionY) const {
    fractionX = (pixelX - f32(safe.x)) / f32(std::max(safe.width, 1u));
    fractionY = (pixelY - f32(safe.y)) / f32(std::max(safe.height, 1u));
}

void ScreenLayout::safeToWindow(f32 fractionX, f32 fractionY, f32& pixelX, f32& pixelY) const {
    pixelX = f32(safe.x) + fractionX * f32(safe.width);
    pixelY = f32(safe.y) + fractionY * f32(safe.height);
}

}  // namespace Host::Render
