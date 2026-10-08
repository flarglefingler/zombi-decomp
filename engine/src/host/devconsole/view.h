#pragma once

#include "devconsole/console.h"
#include "devconsole/input_line.h"
#include "devconsole/text_renderer.h"
#include "platform/app.h"

// The developer console's window (docs/devconsole.md, The window): a translucent black bar that
// drops from the top of the frame when ` (or ~) is pressed, with the scrollback, the input line and
// its caret, the history (Up, Down), Tab's completion and copy and paste. Its variables: con_open,
// con_height, con_font.
namespace devconsole {

class View {
public:
    View(Console& console, bool live);

    bool open() const { return open_; }
    void setOpen(bool open);
    bool visible() const { return (open_ || slide_ > 0) && !hidden_; }
    // Left out of the frame while hidden (screenshot's frame)
    void setHidden(bool hidden) { hidden_ = hidden; }

    // A key press: the toggle key opens or closes it; while it's open it takes every key. True
    // when it took the key.
    bool keyPress(const platform::KeyPress& key);
    // Typed text (the platform's text input: a key's character, a dead key's or an input method's),
    // into the input line while it's open. True when it took it.
    bool textInput(const char* utf8);
    // What an input method is composing, shown at the caret, underlined, until it's typed
    void setComposition(const char* utf8) { composition_ = utf8; }
    // Every frame: the slide, the caret's blink, the wheel scrolling the scrollback while open
    void update(f32 dt, f32 wheel);
    // The panel into the batch (`scale`: pixels per point); where its bottom is, in pixels
    f32 draw(TextRenderer& text, u32 width, u32 height, f32 scale);
    // The font's size in pixels at that scale (con_font is in points)
    f32 fontPixels(f32 scale) const { return font_ * scale; }
    // Pixels per point: the window's backing scale (2 on a Retina screen), 1 offscreen
    f32 pixelScale() const;
    // A line at the panel's bottom right (the build), in grey
    void setCorner(std::string corner) { corner_ = std::move(corner); }

private:
    void complete();
    void submit();

    Console& console_;
    InputLine input_;
    bool live_;
    bool open_ = false, hidden_ = false;
    f32 slide_ = 0;   // 0 closed, 1 open
    f32 blink_ = 0;   // the caret's clock
    i32 scroll_ = 0;  // rows scrolled up from the newest
    u64 seen_ = 0;    // the console's lines when last drawn, to keep a scrolled view still
    i32 rows_ = 10;   // rows the scrollback showed at the last draw (PageUp's step)
    f32 height_ = 0.4f;  // con_height: the panel's share of the frame's height
    f32 font_ = 13;      // con_font: points
    std::string corner_;
    std::string composition_;  // the input method's text being composed
};

}  // namespace devconsole
