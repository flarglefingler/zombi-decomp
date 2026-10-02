#include "devconsole/handler.h"

#import <AppKit/AppKit.h>

namespace devconsole {

Handler::Handler(Console& console, platform::AppHandler& viewer)
    : console_(console), viewer_(viewer) {
    // quit closes the window the way its close button does (the app ends with its last window)
    console_.onQuit = [] { [NSApp terminate:nil]; };
}

void Handler::update(f32 dt, const platform::Input& input) {
    console_.runStartup();  // the first frame: autoexec.cfg, then the +commands
    console_.pollLog();
    viewer_.update(dt, input);
}

void Handler::render(void* commandBuffer, void* pass, u32 width, u32 height) { viewer_.render(commandBuffer, pass, width, height); }

}  // namespace devconsole
