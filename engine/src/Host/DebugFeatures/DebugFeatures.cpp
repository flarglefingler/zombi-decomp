// DebugFeatures (the window's side of the retail game's developer features, ZD_DEBUG; docs/debug_features.md):
// draws the text the DLL's developer menus and displays print (a printer the retail game never sets) over the
// finished frame, through the status overlay's TextRenderer. The constructor prints the one start-up line of what
// is on; attach() hands the renderer the draw callback only when a feature that needs the window is on.
// Portable: no OS code, and no Objective-C (it was an Objective-C++ file with none in it).
// Was: debug_features.mm (debug_features.h is DebugFeatures.h).

#include "DebugFeatures/DebugFeatures.h"

#include <algorithm>
#include <cstdio>

#include "Abi/Inspection.h"
#include "App/ExeOptions.h"
#include "Gear/Logging/DebugSwitches.h"
#include "Gear/Logging/Trace.h"
#include "Overlay/TextRenderer.h"
#include "Camera/View.h"
#include "K3D/WorldVisuals.h"
#include "Render/Renderer.h"
#include "Tools/Play/PlayerSession.h"

namespace Host::DebugFeatures {

namespace {

// How many lines of the DLL's printer one frame holds (the buffer debugTextGet fills)
constexpr i32 kMaxTextLines = 256;

// The text's size: about 47 lines to the screen's height (14 pixels at 720p), never under 9 pixels
constexpr f32 kSmallestFont = 9.0f;
constexpr f32 kLinesPerScreenHeight = 45.0f;

// The longest value of the pages (the Cheat page's 42-character DRC level, drawn from x = 0.6) must end before
// the marker column at x = 0.9: it gets 0.3 of the screen's width
constexpr f32 kLongestValueColumns = 42.0f;
constexpr f32 kValueSpaceOfWidth = 0.3f;

// The pages darken the game behind them: black with this alpha (of 255)
constexpr u8 kMenuDarkenAlpha = 120;

// The shadow's offset in pixels grows with the font (1 pixel at the smallest) and its alpha is the line's over this
constexpr f32 kShadowFontDivisor = 14.0f;
constexpr f32 kShadowAlphaDivisor = 1.3f;

}  // namespace

struct DebugFeatures::Impl {
    // The renderer's second overlay: the lines of the last frame. The DLL hands its printer (DAT_10397C88 vt+0x18)
    // x and y as fractions of the screen (0.5 is the middle); the game's screen is its viewport, the 16:9 rectangle
    // it draws the 3D view, FIRe and every menu into and letterboxes in a window of another aspect
    // (k3d::displayViewport, 0x48D2D0), so the fractions are of that rectangle, not of the window.
    // The game's printer's lines and the menu's state, from the live session (the main thread, at the hand-over)
    void prepare() {
        Host::Tools::PlayerSession* session = session_ ? session_() : nullptr;
        lineCount_ = session ? session->debugTextGet(lines_, kMaxTextLines) : 0;
        menu_ = session && lineCount_ > 0 && session->debugMenuActive();
    }

    // Paints them (the render thread)
    void draw(Render::CommandBufferHandle commandBuffer, Render::TextureHandle texture, u32 width, u32 height) {
        const DebugTextLineReport* lines = lines_;
        const i32 lineCount = lineCount_;
        if (lineCount <= 0) return;

        const bool menu = menu_;

        // The game's screen inside the window
        LyN::K3D::Viewport screen = LyN::K3D::displayViewport(LyN::K3D::renderGlobals().ratio, width, height);
        if (screen.width == 0 || screen.height == 0) screen = {0, 0, width, height};

        const f32 left = f32(screen.x);
        const f32 top = f32(screen.y);
        const f32 w = f32(screen.width);
        const f32 h = f32(screen.height);

        // About 47 lines to the screen's height (14 pixels at 720p), and so narrow a character that the longest value
        // of the pages (the Cheat page's 42-character DRC level, drawn from x = 0.6) ends before the marker column
        // at x = 0.9: the fraction of the screen is the same at any size, in the pixels of the drawable (a Retina
        // window's included)
        const f32 longestValue = kLongestValueColumns;
        const f32 valueSpace = kValueSpaceOfWidth * w;
        f32 font = std::max(kSmallestFont, h / kLinesPerScreenHeight);

        text_.begin(width, height, font);
        while (font > kSmallestFont && text_.charWidth() * longestValue > valueSpace)
            text_.begin(width, height, font -= 1.0f);

        // The pages darken the game behind them, over the game's screen only
        if (menu) text_.rect(left, top, w, h, {0, 0, 0, kMenuDarkenAlpha});

        const f32 shadow = std::max(1.0f, std::round(font / kShadowFontDivisor));
        for (i32 i = 0; i < lineCount; ++i) {
            const DebugTextLineReport& line = lines[i];
            const Host::Overlay::Color colour{u8(line.argb >> 16), u8(line.argb >> 8), u8(line.argb),
                                              u8(line.argb >> 24)};

            // Kept inside the screen: a row that would run off its right edge or below its bottom is moved in
            const f32 columns = f32(Host::Overlay::TextRenderer::columns(line.text));
            const f32 x = std::min(left + line.x * w, left + w - columns * text_.charWidth());
            const f32 y = std::min(top + line.y * h, top + h - text_.lineHeight());

            text_.text(x + shadow, y + shadow, line.text, {0, 0, 0, u8(colour.a / kShadowAlphaDivisor)});
            text_.text(x, y, line.text, colour);
        }

        text_.draw(commandBuffer, texture);
    }

    std::function<Host::Tools::PlayerSession*()> session_;
    Host::Overlay::TextRenderer text_;
    DebugTextLineReport lines_[kMaxTextLines];
    i32 lineCount_ = 0;
    bool menu_ = false;
};

DebugFeatures::DebugFeatures() : impl_(std::make_unique<Impl>()) {
    // The features that are on, then the exe's options given (/Region:JP, ZD_EXE_FLAGS...: Host/App/ExeOptions.h)
    std::string line = Gear::debugStartupLine();
    const std::string options = Host::App::givenText(Host::App::exeOptions());
    if (!options.empty()) line += (line.empty() ? "ZD_DEBUG: exe options " : "; exe options ") + options;
    // Four other switches turn a feature on besides ZD_DEBUG, so the line is written whatever the channel's switch says
    if (!line.empty()) Gear::traceWrite(Gear::Channel::DebugFeatures, "%s\n", line.c_str());
}

DebugFeatures::~DebugFeatures() = default;

bool DebugFeatures::on() const {
    return Gear::debugFeature(Gear::DebugFeature::Menu) || Gear::debugFeature(Gear::DebugFeature::Displays);
}

void DebugFeatures::attach(Host::Render::Renderer* renderer, std::function<Host::Tools::PlayerSession*()> session) {
    impl_->session_ = std::move(session);

    if (!on() || !renderer) return;
    Impl* impl = impl_.get();
    renderer->setDebugOverlay([impl](Render::CommandBufferHandle commandBuffer, Render::TextureHandle texture,
                                     u32 width, u32 height) { impl->draw(commandBuffer, texture, width, height); },
                              [impl] { impl->prepare(); });
}

}  // namespace Host::DebugFeatures
