#include "devconsole/handler.h"

#import <AppKit/AppKit.h>
#import <Metal/Metal.h>

#include "render/renderer.h"

namespace devconsole {

Handler::Handler(Console& console, ViewerLink& link, View& view, Overlay& overlay, RenderCommands& render, GameCommands& game,
                 platform::AppHandler& viewer)
    : console_(console), link_(link), view_(view), overlay_(overlay), render_(render), game_(game), viewer_(viewer) {
    // quit closes the window the way its close button does (the app ends with its last window)
    console_.onQuit = [] { [NSApp terminate:nil]; };
}

Handler::~Handler() {
    if (lastFrame_) CFRelease(lastFrame_);
}

void Handler::update(f32 dt, const platform::Input& input) {
    console_.frame();       // wait's frames (a wait the start-up runs counts from the next frame)
    console_.runStartup();  // the first frame: autoexec.cfg, then the +commands
    console_.pollLog();
    // pick: the last frame's pixel, from its camera (the viewer hasn't moved it yet)
    if (const RenderCommands::PendingPick p = render_.takePick(); p.wanted) pick(p);
    screenshot_ = render_.takeScreenshot();
    view_.setHidden(!screenshot_.empty());  // the shot without the console's window
    view_.update(dt, input.scroll);
    overlay_.frame(dt);
    // While the console is open the viewer sees no keys, buttons or mouse movement
    static const platform::Input none;
    platform::Input in = view_.open() ? none : input;
    const f32 frameTime = game_.frameTime(dt);  // timescale
    game_.beforeFrame(frameTime, in);            // noclip
    viewer_.update(frameTime, in);
    game_.afterFrame();  // zombie_omniscient
}

void Handler::render(void* commandBuffer, void* pass, u32 width, u32 height) {
    viewer_.render(commandBuffer, pass, width, height);
    if (!screenshot_.empty() && link_.renderer) {
        link_.renderer->captureOutput(commandBuffer, pass, screenshot_);
        console_.printf(Level::Info, "screenshot: %s", screenshot_.c_str());
        screenshot_.clear();
        view_.setHidden(false);
    }
    if (lastFrame_) CFRelease(lastFrame_);
    lastFrame_ = const_cast<void*>(CFRetain(commandBuffer));
    lastWidth_ = width;
    lastHeight_ = height;
}

void Handler::pick(const RenderCommands::PendingPick& p) {
    if (!link_.renderer || !lastFrame_ || !link_.camera) {
        console_.print(Level::Warn, "pick: no frame yet");
        return;
    }
    // its depth must be written: the platform committed it after render()
    [(__bridge id<MTLCommandBuffer>)lastFrame_ waitUntilCompleted];
    const i32 x = p.x < 0 ? i32(lastWidth_ / 2) : p.x, y = p.y < 0 ? i32(lastHeight_ / 2) : p.y;
    if (x < 0 || y < 0 || u32(x) >= lastWidth_ || u32(y) >= lastHeight_) {
        console_.printf(Level::Warn, "pick: %d,%d is outside the %ux%u frame", x, y, lastWidth_, lastHeight_);
        return;
    }
    link_.renderer->pick(link_.camera(), lastWidth_, lastHeight_, u32(x), u32(y));
}

}  // namespace devconsole
