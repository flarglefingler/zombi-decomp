#pragma once

#include "devconsole/console.h"
#include "devconsole/viewer_link.h"
#include "platform/app.h"

// The live window's side of the developer console (docs/devconsole.md): zd_viewer's handler
// wrapped, so the console sees the frame first. It runs the start-up commands on the first frame.
namespace devconsole {

class Handler : public platform::AppHandler {
public:
    Handler(Console& console, platform::AppHandler& viewer);

    void update(f32 dt, const platform::Input& input) override;
    void render(void* commandBuffer, void* pass, u32 width, u32 height) override;
    const char* status() override { return viewer_.status(); }
    bool escape() override { return viewer_.escape(); }
    bool wantsMouseCapture() override { return viewer_.wantsMouseCapture(); }

private:
    Console& console_;
    platform::AppHandler& viewer_;
};

}  // namespace devconsole
