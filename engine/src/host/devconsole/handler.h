#pragma once

#include <string>

#include "devconsole/console.h"
#include "devconsole/game_commands.h"
#include "devconsole/overlay.h"
#include "devconsole/render_commands.h"
#include "devconsole/view.h"
#include "devconsole/viewer_link.h"
#include "platform/app.h"

// The live window's side of the developer console (docs/devconsole.md, The window): zd_viewer's
// handler wrapped, so the console sees the keys and the frame first. While the console is open the
// viewer gets no input (the game runs on, its player standing still) and the mouse is released;
// when it closes both come back. The start-up commands run on the first frame; pick and
// screenshot are done around the frames.
namespace devconsole {

class Handler : public platform::AppHandler {
public:
    Handler(Console& console, ViewerLink& link, View& view, Overlay& overlay, RenderCommands& render, GameCommands& game,
            platform::AppHandler& viewer);
    ~Handler() override;

    void update(f32 dt, const platform::Input& input) override;
    void render(void* commandBuffer, void* pass, u32 width, u32 height) override;
    const char* status() override { return viewer_.status(); }
    bool escape() override { return viewer_.escape(); }
    bool wantsMouseCapture() override { return !view_.open() && viewer_.wantsMouseCapture(); }
    bool keyPress(const platform::KeyPress& key) override { return view_.keyPress(key) || viewer_.keyPress(key); }
    // The typed text, while the console's window is open (the platform's text input: dead keys and
    // input methods)
    bool wantsTextInput() override { return view_.open() || viewer_.wantsTextInput(); }
    void textInput(const char* utf8) override {
        if (!view_.textInput(utf8)) viewer_.textInput(utf8);
    }
    void textComposition(const char* utf8) override { view_.setComposition(utf8); }

private:
    void pick(const RenderCommands::PendingPick& pick);

    Console& console_;
    ViewerLink& link_;
    View& view_;
    Overlay& overlay_;
    RenderCommands& render_;
    GameCommands& game_;
    platform::AppHandler& viewer_;
    void* lastFrame_ = nullptr;  // the last frame's command buffer (retained), which pick waits for
    u32 lastWidth_ = 0, lastHeight_ = 0;
    std::string screenshot_;     // this frame's
};

}  // namespace devconsole
