#include "DebugFeatures/DebugFeatures.h"

#include <algorithm>
#include <cstdio>

#include "Abi/Inspection.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Overlay/TextRenderer.h"
#include "Camera/display_viewport.h"
#include "K3D/WorldVisuals.h"
#include "Render/Renderer.h"
#include "Tools/Play/PlayerSession.h"

namespace Host::DebugFeatures {

struct DebugFeatures::Impl {
    // The renderer's second overlay: the lines of the last frame. The DLL hands its printer (DAT_10397C88 vt+0x18)
    // x and y as fractions of the screen (0.5 is the middle); the game's screen is its viewport, the 16:9 rectangle
    // it draws the 3D view, FIRe and every menu into and letterboxes in a window of another aspect
    // (k3d::displayViewport, 0x48D2D0), so the fractions are of that rectangle, not of the window.
    void draw(void* commandBuffer, void* texture, u32 width, u32 height) {
        Host::Tools::PlayerSession* session = session_ ? session_() : nullptr;
        if (!session) return;
        DebugTextLineReport lines[256];
        const i32 n = session->debugTextGet(lines, 256);
        if (n <= 0) return;
        const bool menu = session->debugMenuActive();
        LyN::K3D::Viewport screen = LyN::K3D::displayViewport(LyN::K3D::renderGlobals().ratio, width, height);
        if (screen.width == 0 || screen.height == 0) screen = {0, 0, width, height};
        const f32 left = f32(screen.x), top = f32(screen.y), w = f32(screen.width), h = f32(screen.height);

        // About 47 lines to the screen's height (14 pixels at 720p), and so narrow a character that the longest value
        // of the pages (the Cheat page's 42-character DRC level, drawn from x = 0.6) ends before the marker column
        // at x = 0.9: the fraction of the screen is the same at any size, in the pixels of the drawable (a Retina
        // window's included)
        const f32 longestValue = 42.0f, valueSpace = 0.3f * w;
        f32 font = std::max(9.0f, h / 45.0f);
        text_.begin(width, height, font);
        while (font > 9.0f && text_.charWidth() * longestValue > valueSpace) text_.begin(width, height, font -= 1.0f);

        // The pages darken the game behind them, over the game's screen only
        if (menu) text_.rect(left, top, w, h, {0, 0, 0, 120});
        const f32 shadow = std::max(1.0f, std::round(font / 14.0f));
        for (i32 i = 0; i < n; ++i) {
            const DebugTextLineReport& l = lines[i];
            const Host::Overlay::Color colour{u8(l.argb >> 16), u8(l.argb >> 8), u8(l.argb), u8(l.argb >> 24)};

            // Kept inside the screen: a row that would run off its right edge or below its bottom is moved in
            const f32 columns = f32(Host::Overlay::TextRenderer::columns(l.text));
            const f32 x = std::min(left + l.x * w, left + w - columns * text_.charWidth());
            const f32 y = std::min(top + l.y * h, top + h - text_.lineHeight());

            text_.text(x + shadow, y + shadow, l.text, {0, 0, 0, u8(colour.a / 1.3f)});
            text_.text(x, y, l.text, colour);
        }

        text_.draw(commandBuffer, texture);
    }

    std::function<Host::Tools::PlayerSession*()> session_;
    Host::Overlay::TextRenderer text_;
};

DebugFeatures::DebugFeatures() : impl_(std::make_unique<Impl>()) {
    const std::string line = Gear::debugStartupLine();
    if (!line.empty()) std::fprintf(stderr, "%s\n", line.c_str());
}

DebugFeatures::~DebugFeatures() = default;

bool DebugFeatures::on() const {
    return Gear::debugFeature(Gear::DebugFeature::Menu) || Gear::debugFeature(Gear::DebugFeature::Displays);
}

void DebugFeatures::attach(Host::Render::Renderer* renderer, std::function<Host::Tools::PlayerSession*()> session) {
    impl_->session_ = std::move(session);
    if (!on() || !renderer) return;
    Impl* m = impl_.get();
    renderer->setDebugOverlay([m](void* cb, void* texture, u32 w, u32 h) { m->draw(cb, texture, w, h); });
}

}  // namespace Host::DebugFeatures
