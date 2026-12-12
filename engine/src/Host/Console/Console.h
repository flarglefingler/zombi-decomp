#pragma once

#include <array>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "Console/Commands.h"
#include "Console/InputLine.h"
#include "Gear/Types.h"
#include "Render/GpuHandle.h"

namespace Host::Render {
class Renderer;
}
namespace Host::Overlay {
class TextRenderer;
}

// Console (header): the developer console of the window and of ZOMBI --headless (ZD_CONSOLE,
// docs/after-finishing/dev-console.md, docs/deviations.md T381). A line of text, opened and closed by the ` key (or
// closed by Esc), that runs the commands of Commands.h: the DLL's own Cheat and Debug pages by name and the options
// of the headless tools. Ours: the retail game has no console. It is off unless ZD_CONSOLE is set: without it nothing
// here reads a key or draws, so the game, the regression's renders and its texts are the game's.
//
// The owner calls frame() once a frame before the game's own frame and, when it says the console holds the keyboard,
// hands the game an empty input. The draw is the renderer's third overlay: prepare() runs at the frame's hand-over
// (the main thread) and copies what the draw reads, so the render thread never reads the console's live state
// (docs/after-finishing/render-thread.md 10.2).
namespace Host::Console {

// What the console reads of one frame's input: the Windows virtual keys held, and the characters typed when the
// platform delivers them (SDL's text input: the keyboard layout's own); without, a US layout's characters come from the
// keys (KeyText.h: the headless mode's scripted input)
struct FrameKeys {
    const bool* vk = nullptr;  // 256 entries
    std::string_view text;
    bool textGiven = false;
};

class Console {
public:
    // Reads ZD_CONSOLE
    Console();
    ~Console();
    Console(const Console&) = delete;
    Console& operator=(const Console&) = delete;

    // Whether ZD_CONSOLE asked for it
    bool enabled() const { return enabled_; }
    bool open() const { return open_; }

    // What the commands reach, and where each printed line is also written (the log; the headless mode's rows)
    void attach(Services services) { services_ = std::move(services); }
    void setMirror(std::function<void(const std::string& line)> mirror) { mirror_ = std::move(mirror); }

    // Gives the renderer the console's draw (the third overlay). Only when enabled.
    void attachRenderer(Host::Render::Renderer& renderer);

    // Every frame, before the game's frame: the keys of the frame (the ` key opens and closes, Esc closes). True while
    // the console holds the keyboard (open, or closed in this frame): the caller then gives the game no input.
    bool frame(f32 dt, const FrameKeys& keys);

    // Esc, when the window takes it before the keys (App.mm): closes. True when it did.
    bool escape();

    // A line as if typed and entered (the headless mode's --console): echoed, then run
    void run(const std::string& line);

    // Whether the window should deliver typed text (Platform::AppHandler::wantsTextInput)
    bool wantsText() const { return enabled_ && open_; }

private:
    struct Line {
        std::string text;
        Tone tone = Tone::Output;
    };

    // What the draw reads, copied at the hand-over
    struct Snapshot {
        bool open = false;
        std::vector<Line> lines;
        std::string input;
        size_t caretByte = 0;
        bool caretOn = false;
        size_t scroll = 0;
        f32 scale = 1;
    };

    void print(const std::string& text, Tone tone);
    void submit();
    void complete();
    bool repeats(u8 key, bool held, bool edge, f32 dt);
    void prepare();
    void draw(Render::CommandBufferHandle commandBuffer, Render::TextureHandle texture, u32 width, u32 height);

    bool enabled_ = false;
    bool open_ = false;
    Services services_;
    std::function<void(const std::string&)> mirror_;

    InputLine line_;
    std::deque<Line> lines_;
    size_t scroll_ = 0;  // lines up from the newest
    std::array<bool, 256> previous_{};
    std::array<f32, 256> repeatDue_{};
    f32 clock_ = 0;  // the caret's blink

    std::unique_ptr<Host::Overlay::TextRenderer> text_;
    Snapshot snapshot_;
};

}  // namespace Host::Console
