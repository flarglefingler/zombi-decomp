#pragma once

#include <memory>
#include <string>
#include <vector>

#include "core/math.h"
#include "devconsole/console.h"
#include "devconsole/viewer_link.h"

namespace nav {
class Modifier;
}
namespace navigation {
class Implementation;
class EditorImplementation;
}

// The renderer's debug switches as console variables (docs/devconsole.md, Variables), live through
// render::DebugSettings, and the render commands: nav_path, pick, probe, screenshot.
namespace devconsole {

class RenderCommands {
public:
    RenderCommands(Console& console, ViewerLink& link);
    ~RenderCommands();

    // pick and screenshot in the live window: what the next frame does (the handler's)
    struct PendingPick {
        bool wanted = false;
        i32 x = -1, y = -1;  // -1: the frame's centre
    };
    PendingPick takePick();
    std::string takeScreenshot();  // its path, "" for none
    void levelChanged();

private:
    void registerVariables();
    void registerCommands();
    // The level state's navmeshes for nav_show and nav_path when the viewer didn't load them
    // (ZD_SHOW_NAVMESH): its worlds' .nav world modifiers, as the viewer loads them
    bool loadNavigation();
    void showNavigation(const std::vector<core::Vec3>& path);

    Console& console_;
    ViewerLink& link_;
    bool collisionHanded_ = false;
    std::unique_ptr<navigation::Implementation> navigation_;
    std::unique_ptr<navigation::EditorImplementation> navEditor_;
    std::vector<std::unique_ptr<nav::Modifier>> navModifiers_;
    bool navHanded_ = false;
    std::vector<core::Vec3> navPath_;
    PendingPick pick_;
    std::string screenshot_;
};

}  // namespace devconsole
