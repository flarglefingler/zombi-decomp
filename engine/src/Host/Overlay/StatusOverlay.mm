#include "Overlay/StatusOverlay.h"

#import <AppKit/AppKit.h>

#include <algorithm>
#include <cmath>

#include "Render/Renderer.h"

namespace Host::Overlay {

namespace {

constexpr Color kText{235, 235, 235, 255}, kBox{0, 0, 0, 150};

// The window's pixels to a point of text: the backing scale of the live window, 1 without one
// (an offscreen render)
f32 pixelScale() {
    NSWindow* window = NSApp.windows.firstObject;
    return window ? f32(window.backingScaleFactor) : 1.0f;
}

}  // namespace

void StatusOverlay::attach(Host::Render::Renderer& renderer, Source source, std::string level) {
    source_ = std::move(source);
    setLevel(std::move(level));
    if (!on_) return;
    renderer.setOverlay([this](void* cb, void* texture, u32 w, u32 h) { draw(cb, texture, w, h); });
}

// One flat translucent box and the lines in it, from the top left corner: 13-point text at the
// window's scale, clipped to the frame
void StatusOverlay::draw(void* commandBuffer, void* texture, u32 width, u32 height) {
    const f32 scale = pixelScale();
    text_.begin(width, height, 13 * scale);
    const f32 cw = text_.charWidth(), lh = text_.lineHeight(), pad = std::round(8 * scale);
    if (width < 4 * pad || height < 4 * pad + lh) return;
    const std::vector<std::string> lines = this->lines();
    size_t columns = 0;
    for (const std::string& line : lines) columns = std::max(columns, TextRenderer::columns(line));
    const f32 boxWidth = std::min(f32(width) - 2 * pad, f32(std::min(columns, size_t(80))) * cw + 2 * pad);
    const size_t rows = std::min(lines.size(), size_t((f32(height) - 4 * pad) / lh));
    const size_t maxColumns = size_t(std::max(1.0f, (boxWidth - 2 * pad) / cw));

    text_.rect(pad, pad, boxWidth, 2 * pad + f32(rows) * lh, kBox);
    for (size_t i = 0; i < rows; ++i) text_.text(2 * pad, 2 * pad + f32(i) * lh, lines[i], kText, maxColumns);
    text_.draw(commandBuffer, texture);
}

}  // namespace Host::Overlay
