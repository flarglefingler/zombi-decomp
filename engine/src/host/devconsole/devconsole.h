#pragma once

#include <memory>

#include "devconsole/viewer_link.h"
#include "platform/app.h"

// zd_viewer's developer console (docs/devconsole.md): a Source-style console (` or ~ opens it),
// console variables over the debug switches, dev commands over the play session's test hooks, a
// debug overlay, +commands on the command line and an autoexec.cfg. Ours, not the game's: it lives
// in host/devconsole, builds into zd_viewer only, and the viewer reaches it through this header
// alone, in a few calls marked "devconsole:" (deleting the folder, its CMake line and those calls
// leaves the viewer as it was). With the console closed and nothing set, it changes nothing the
// viewer draws or prints.
namespace devconsole {

class DevConsole {
public:
    // First thing in main: takes the +commands out of argv (argc shrinks), starts copying the log
    // into the scrollback, and sets the variables read when the level loads (hide, ...) from
    // autoexec.cfg and the +commands.
    DevConsole(int& argc, char** argv);
    ~DevConsole();

    // Once the level is loaded and the renderer and play session are made
    void attach(const ViewerLink& link);
    // The play session replaced the loaded scene during an in-process area change.
    void levelChanged(const k3d::Scene& scene, const cob::World& collision,
                      const std::vector<u32>& worlds, std::string level);
    // Offscreen (--screenshot): runs autoexec.cfg's and the +commands once, before the frames are
    // played or rendered (a second call does nothing)
    void runStartup();
    // The live window: the viewer's handler wrapped by the console's (the key, the input it pauses
    // while open, its frame), and where the view now lives
    platform::AppHandler& wrap(platform::AppHandler& viewer, std::function<render::Camera&()> camera,
                               std::function<bool()> playing);

    struct Impl;

private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace devconsole
