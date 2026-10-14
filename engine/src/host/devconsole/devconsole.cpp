#include "devconsole/devconsole.h"

#include "devconsole/build_info.h"
#include "devconsole/console.h"
#include "devconsole/env_vars.h"
#include "devconsole/game_commands.h"
#include "devconsole/handler.h"
#include "devconsole/level_commands.h"
#include "devconsole/overlay.h"
#include "devconsole/render_commands.h"
#include "devconsole/text_renderer.h"
#include "devconsole/view.h"
#include "render/renderer.h"

namespace devconsole {

struct DevConsole::Impl {
    explicit Impl(Launch launch)
        : console(std::move(launch)), view(console, !console.launch().offscreen), overlay(console, link) {
        view.setCorner("ZOMBI " + buildInfo());
    }

    // The renderer's overlay (render::Renderer::setOverlay), every frame: the console's window and
    // dev_overlay. With both off nothing is encoded, so the frame is the viewer's alone.
    void drawFrame(void* commandBuffer, void* texture, u32 width, u32 height) {
        console.pollLog();
        if (!view.visible() && !overlay.on()) return;
        const f32 scale = view.pixelScale();
        f32 panelBottom = 0;
        if (view.visible()) {
            text.begin(width, height, view.fontPixels(scale));
            panelBottom = view.draw(text, width, height, scale);
            text.draw(commandBuffer, texture);
        }
        if (overlay.on()) {
            const f32 overlayScale = scale * overlay.scale();
            overlayText.begin(width, height, 13 * overlayScale);
            overlay.draw(overlayText, width, height, panelBottom, overlayScale);
            overlayText.draw(commandBuffer, texture);
        }
    }

    Console console;
    ViewerLink link;  // (before the parts that keep a reference to it)
    View view;
    Overlay overlay;
    TextRenderer text;
    TextRenderer overlayText;  // separate atlas: overlay size does not change the console's font
    std::unique_ptr<RenderCommands> render;  // (attach: they need the renderer and the session)
    std::unique_ptr<GameCommands> game;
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
    m->render = std::make_unique<RenderCommands>(m->console, m->link);
    m->game = std::make_unique<GameCommands>(m->console, m->link);
    m->overlay.setTimescale(m->game->timescale());
    if (m->link.renderer)
        m->link.renderer->setOverlay([m](void* cb, void* texture, u32 w, u32 h) { m->drawFrame(cb, texture, w, h); });
}

void DevConsole::levelChanged(const k3d::Scene& scene, const cob::World& collision,
                              const std::vector<u32>& worlds, std::string level) {
    Impl* m = impl_.get();
    m->link.scene = &scene;
    m->link.collision = &collision;
    m->link.worlds = worlds;
    m->link.level = std::move(level);
    if (m->render) m->render->levelChanged();
}

void DevConsole::runStartup() { impl_->console.runStartup(); }

platform::AppHandler& DevConsole::wrap(platform::AppHandler& viewer, std::function<render::Camera&()> camera,
                                       std::function<bool()> playing) {
    impl_->link.camera = std::move(camera);
    impl_->link.playing = std::move(playing);
    impl_->link.status = [&viewer] { return viewer.status(); };
    impl_->handler =
        std::make_unique<Handler>(impl_->console, impl_->link, impl_->view, impl_->overlay, *impl_->render, *impl_->game, viewer);
    return *impl_->handler;
}

}  // namespace devconsole
