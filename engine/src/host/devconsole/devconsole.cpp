#include "devconsole/devconsole.h"

#include "devconsole/console.h"
#include "devconsole/env_vars.h"
#include "devconsole/handler.h"
#include "devconsole/level_commands.h"

namespace devconsole {

struct DevConsole::Impl {
    explicit Impl(Launch launch) : console(std::move(launch)) {}
    Console console;
    ViewerLink link;
    std::unique_ptr<Handler> handler;
};

DevConsole::DevConsole(int& argc, char** argv) : impl_(std::make_unique<Impl>(Launch::take(argc, argv))) {
    Console& c = impl_->console;
    registerEnvVars(c.registry());
    c.applyEarly();  // hide, show_hidden...: before the level loads
}

DevConsole::~DevConsole() = default;

void DevConsole::attach(const ViewerLink& link) {
    impl_->link = link;
    registerLevelCommands(impl_->console, impl_->link);
}

void DevConsole::runStartup() { impl_->console.runStartup(); }

platform::AppHandler& DevConsole::wrap(platform::AppHandler& viewer, std::function<render::Camera&()> camera,
                                       std::function<bool()> playing) {
    impl_->link.camera = std::move(camera);
    impl_->link.playing = std::move(playing);
    impl_->handler = std::make_unique<Handler>(impl_->console, viewer);
    return *impl_->handler;
}

}  // namespace devconsole
