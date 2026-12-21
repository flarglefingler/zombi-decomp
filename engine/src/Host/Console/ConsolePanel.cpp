// ConsolePanel (source): how the developer console is drawn over the finished frame (Console.h). The renderer calls
// prepare() when the frame is handed over (the main thread: it copies the lines, the line being typed and the blink)
// and draw() on the render thread, which reads only that copy (docs/after-finishing/render-thread.md 10.2). The panel is
// one flat translucent rectangle over the top of the window, the screen's lines above the prompt, through the status
// overlay's text renderer (Overlay/TextRenderer.h). Ours.
#include <algorithm>
#include <cmath>

#include "Console/Console.h"
#include "Overlay/TextRenderer.h"
#include "Platform/Platform.h"
#include "Render/Renderer.h"

namespace Host::Console {

namespace {

using Host::Overlay::Color;

// The text is 13 points at the window's scale (as the status overlay's), 8 points of padding; the panel covers the
// top 45% of the window, and the frame must be tall enough for two lines
constexpr i32 kFontPoints = 13;
constexpr i32 kPaddingPoints = 8;
constexpr f32 kPanelShare = 0.45f;
constexpr size_t kMostLinesDrawn = 80;

// The caret blinks twice a second
constexpr f32 kBlinksPerSecond = 2.0f;

constexpr Color kPanel{0, 0, 0, 205};
constexpr Color kRule{255, 255, 255, 90};
constexpr Color kInput{255, 255, 255, 255};
constexpr Color kOutput{205, 205, 205, 255};
constexpr Color kError{255, 150, 110, 255};
constexpr Color kCaret{255, 255, 255, 170};

Color toneColor(Tone tone) {
    switch (tone) {
        case Tone::Input:
            return kInput;
        case Tone::Error:
            return kError;
        case Tone::Output:
            return kOutput;
    }

    return kOutput;
}

}  // namespace

void Console::attachRenderer(Host::Render::Renderer& renderer) {
    // A host can enable the console after the renderer starts.
    text_ = std::make_unique<Host::Overlay::TextRenderer>(true);
    renderer.setConsoleOverlay([this](Render::CommandBufferHandle commandBuffer, Render::TextureHandle texture,
                                      u32 width, u32 height) { draw(commandBuffer, texture, width, height); },
                               [this] { prepare(); });
}

// The main thread, at the hand-over
void Console::prepare() {
    snapshot_.open = open_;
    if (!open_) return;
    snapshot_.lines.assign(lines_.begin(), lines_.end());
    snapshot_.input = line_.text();
    snapshot_.caretByte = line_.caret();
    snapshot_.caretOn = std::fmod(clock_ * kBlinksPerSecond, 1.0f) < 0.5f;
    snapshot_.scroll = scroll_;
    snapshot_.scale = Host::Platform::windowBackingScale();
}

// The render thread
void Console::draw(Render::CommandBufferHandle commandBuffer, Render::TextureHandle texture, u32 width, u32 height) {
    const Snapshot& state = snapshot_;
    if (!state.open || !text_) return;

    text_->begin(width, height, kFontPoints * state.scale);
    const f32 charWidth = text_->charWidth();
    const f32 lineHeight = text_->lineHeight();
    const f32 padding = std::round(kPaddingPoints * state.scale);
    const f32 panelHeight = std::round(f32(height) * kPanelShare);
    if (width < 4 * padding || panelHeight < 2 * lineHeight + 3 * padding) return;

    // The rows above the prompt, the newest at the bottom (scrolled up by PageUp)
    const size_t rows = std::min(kMostLinesDrawn, size_t((panelHeight - 3 * padding) / lineHeight) - 1);
    const size_t columns = size_t(std::max(1.0f, (f32(width) - 2 * padding) / charWidth));
    text_->rect(0, 0, f32(width), panelHeight, kPanel);
    text_->rect(0, panelHeight - 1, f32(width), 1, kRule);

    const size_t total = state.lines.size();
    const size_t newest = total > state.scroll ? total - state.scroll : 0;
    const size_t first = newest > rows ? newest - rows : 0;
    f32 y = padding;
    for (size_t i = first; i < newest; ++i, y += lineHeight)
        text_->text(padding, y, state.lines[i].text, toneColor(state.lines[i].tone), columns);

    // The prompt: the line being typed, scrolled sideways so the caret stays in view
    const f32 promptY = panelHeight - padding - lineHeight;
    const std::string prompt = "> ";
    const std::string& input = state.input;
    const size_t caretColumn = Host::Overlay::TextRenderer::columns(input.substr(0, state.caretByte));
    const size_t visible = columns > prompt.size() + 1 ? columns - prompt.size() - 1 : 1;
    const size_t startColumn = caretColumn >= visible ? caretColumn - visible + 1 : 0;
    const std::string shown = input.substr(Host::Overlay::TextRenderer::byteOffset(input, startColumn));
    text_->text(padding, promptY, prompt, kInput);
    text_->text(padding + f32(prompt.size()) * charWidth, promptY, shown, kInput, visible + 1);
    if (state.caretOn)
        text_->rect(padding + f32(prompt.size() + caretColumn - startColumn) * charWidth, promptY, charWidth,
                    lineHeight, kCaret);

    text_->draw(commandBuffer, texture);
}

}  // namespace Host::Console
