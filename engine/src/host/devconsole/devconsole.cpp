#include "devconsole/devconsole.h"

#include "devconsole/console.h"
#include "devconsole/env_vars.h"
#include "devconsole/handler.h"
#include "devconsole/level_commands.h"
#include "devconsole/text_renderer.h"
#include "devconsole/view.h"
#include "render/renderer.h"

namespace devconsole {

struct DevConsole::Impl {
    explicit Impl(Launch launch) : console(std::move(launch)), view(console, !console.launch().offscreen) {}

    // The renderer's overlay (render::Renderer::setOverlay), every frame: the console's window. With
    // the window closed nothing is encoded, so the frame is the viewer's alone.
    void drawFrame(void* commandBuffer, void* texture, u32 width, u32 height) {
        console.pollLog();
        if (!view.visible()) return;
        const f32 scale = view.pixelScale();
        text.begin(width, height, view.fontPixels(scale));
        view.draw(text, width, height, scale);
        text.draw(commandBuffer, texture);
    }

    Console console;
    View view;
    TextRenderer text;
    ViewerLink link;
    std::unique_ptr<Handler> handler;
};

DevConsole::DevConsole(int& argc, char** argv) : impl_(std::make_unique<Impl>(Launch::take(argc, argv))) {
    Console& c = impl_->console;
    registerEnvVars(c.registry());
    c.applyEarly();  // hide, show_hidden...: before the level loads
}

// (the renderer, made after the console in main, is gone by now with the overlay it held)
DevConsole::~DevConsole() = default;

void DevConsole::attach(const ViewerLink& link) {
    Impl* m = impl_.get();
    m->link = link;
    registerLevelCommands(m->console, m->link);
    if (m->link.renderer)
        m->link.renderer->setOverlay([m](void* cb, void* texture, u32 w, u32 h) { m->drawFrame(cb, texture, w, h); });
}

void DevConsole::runStartup() { impl_->console.runStartup(); }

platform::AppHandler& DevConsole::wrap(platform::AppHandler& viewer, std::function<render::Camera&()> camera,
                                       std::function<bool()> playing) {
    impl_->link.camera = std::move(camera);
    impl_->link.playing = std::move(playing);
    impl_->handler = std::make_unique<Handler>(impl_->console, impl_->view, viewer);
    return *impl_->handler;
}

}  // namespace devconsole
