#pragma once

#include <functional>
#include <string>
#include <vector>

#include "core/types.h"

namespace big {
class Library;
}
namespace cob {
class World;
}
namespace k3d {
class Assets;
struct Scene;
}
namespace render {
class Renderer;
struct Camera;
}
namespace tools {
class PlayerSession;
}

namespace devconsole {

// What zd_viewer hands the developer console once the level is loaded (docs/devconsole.md): what
// it reads (the overlay, getpos, probe) and drives (the renderer's debug settings, the play
// session's test hooks). The console never reaches past these into the engine or the gamecode.
struct ViewerLink {
    render::Renderer* renderer = nullptr;
    const big::Library* library = nullptr;
    const k3d::Scene* scene = nullptr;
    k3d::Assets* assets = nullptr;
    const cob::World* collision = nullptr;  // the level's collision objects (col_show)
    std::vector<u32> worlds;                // the loaded worlds (the navigation for nav_show)
    std::string level;                      // what was loaded: --wog's level state, or --map's text
    tools::PlayerSession* player = nullptr; // the play session; null without the gamecode library
    // The view the frame renders (the free camera, or the player's) and whether it's the player's
    std::function<render::Camera&()> camera;
    std::function<bool()> playing;
    // The viewer's status line (what the window title showed until 2026-10-02): while flying, the
    // camera as --camera takes it, the draws, the camera's sector and the sound areas
    std::function<const char*()> status;
};

}  // namespace devconsole
