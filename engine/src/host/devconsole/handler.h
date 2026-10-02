#pragma once

#include "devconsole/console.h"
#include "devconsole/overlay.h"
#include "devconsole/view.h"
#include "platform/app.h"

// The live window's side of the developer console (docs/devconsole.md, The window): zd_viewer's
// handler wrapped, so the console sees the keys and the frame first. While the console is open the
// viewer gets no input (the game runs on, its player standing still) and the mouse is released;
// when it closes both come back. The start-up commands run on the first frame.
namespace devconsole {

class Handler : public platform::AppHandler {
public:
    Handler(Console& console, View& view, Overlay& overlay, platform::AppHandler& viewer);

    void update(f32 dt, const platform::Input& input) override;
    void render(void* commandBuffer, void* pass, u32 width, u32 height) override;
    const char* status() override { return viewer_.status(); }
    bool escape() override { return viewer_.escape(); }
    bool wantsMouseCapture() override { return !view_.open() && viewer_.wantsMouseCapture(); }
    bool keyPress(const platform::KeyPress& key) override { return view_.keyPress(key) || viewer_.keyPress(key); }

private:
    Console& console_;
    View& view_;
    Overlay& overlay_;
    platform::AppHandler& viewer_;
};

}  // namespace devconsole
