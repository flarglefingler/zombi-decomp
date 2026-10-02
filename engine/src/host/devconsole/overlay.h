#pragma once

#include <string>
#include <vector>

#include "devconsole/console.h"
#include "devconsole/text_renderer.h"
#include "devconsole/viewer_link.h"

// dev_overlay (docs/devconsole.md, The overlay): text at the frame's top left with the build, the
// frame rate, the level state, the view (the player's feet, yaw and pitch, or the free camera),
// the player's behaviour, health, stamina, weapon and ammunition, the zombies and the game time.
// The gameplay values are read through what the play session already exposes (its state and
// zombie lists, abi/tools.h, and the engine's objects and TIME), never the gamecode's internals.
namespace devconsole {

class Overlay {
public:
    Overlay(Console& console, const ViewerLink& link);

    bool on() const { return on_; }
    // Every live frame: the real frame time, for the frame rate
    void frame(f32 dt);
    // The lines as they are now
    std::vector<std::string> lines();
    // Into the batch, from `top` (below the console's window when it's open)
    void draw(TextRenderer& text, f32 top, f32 scale);
    // timescale, shown when it isn't 1 (set by the game commands)
    void setTimescale(const f32* timescale) { timescale_ = timescale; }

private:
    const ViewerLink& link_;
    bool on_ = false;
    f32 frameMs_ = 0;      // smoothed
    bool measured_ = false;
    f32 zombiesAge_ = 1e9f;  // since the zombie line was read (the list is read four times a second)
    std::string zombieLine_;
    const f32* timescale_ = nullptr;
};

}  // namespace devconsole
