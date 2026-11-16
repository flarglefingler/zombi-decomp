#pragma once

#include <functional>
#include <memory>

#include "Gear/Core/Types.h"

namespace Host::Render {
class Renderer;
}
namespace Host::Tools {
class PlayerSession;
}

// The window's side of the retail game's own developer features (ZD_DEBUG, Gear/Logging/DebugSwitches.h,
// docs/debug_features.md): the text the DLL's developer menus and displays print (a printer the retail
// game never sets) drawn over the finished frame. (Their keys, F10 and the menu buttons the DLL reads from
// a pad, are read from the game's input in tools::PlayerSession, so the headless mode has them too.)
// With every ZD_DEBUG feature off it prints and draws nothing. Not the status overlay
// (Host/Overlay, ours): this is the game's.
namespace Host::DebugFeatures {

class DebugFeatures {
public:
    // First thing in main: prints the one start-up line of what is on (stderr), nothing when nothing is
    DebugFeatures();
    ~DebugFeatures();

    // Whether any feature that needs the window (the developer menus, the displays) is on
    bool on() const;

    // Once the renderer and the play session exist (the session may be made later)
    void attach(Host::Render::Renderer* renderer, std::function<Host::Tools::PlayerSession*()> session);
    struct Impl;

private:
    std::unique_ptr<Impl> impl_;
};

}  // namespace Host::DebugFeatures
