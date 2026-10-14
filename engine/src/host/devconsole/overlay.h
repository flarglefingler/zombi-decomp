#pragma once

#include <array>
#include <string>
#include <vector>

#include "core/math.h"
#include "devconsole/console.h"
#include "devconsole/label_layout.h"
#include "devconsole/text_renderer.h"
#include "devconsole/viewer_link.h"

// Host-only diagnostic modes (docs/devconsole.md, The overlay).
// The gameplay values are read through what the play session already exposes (its state and
// zombie lists, abi/tools.h, and the engine's objects and TIME), never the gamecode's internals.
namespace devconsole {

class Overlay {
public:
    Overlay(Console& console, const ViewerLink& link);

    bool on() const { return mode_ != 0; }
    // Every live frame: the real frame time, for the frame rate
    void frame(f32 dt);
    // The lines as they are now
    std::vector<std::string> lines();
    // Into the batch, from `top` (below the console's window when it's open)
    void draw(TextRenderer& text, u32 width, u32 height, f32 top, f32 scale);
    // timescale, shown when it isn't 1 (set by the game commands)
    void setTimescale(const f32* timescale) { timescale_ = timescale; }

private:
    bool diagnostics() const { return mode_ == 3 || mode_ == 5; }
    bool labels() const { return mode_ >= 4; }
    void refreshZombies();
    f32 drawDiagnostics(TextRenderer& text, f32 x, f32 y, f32 width, f32 bottom, f32 pad);
    void drawEntities(TextRenderer& text, u32 width, u32 height, f32 top, f32 pad, std::vector<LabelBox> obstacles);
    const Console& console_;
    const ViewerLink& link_;
    i32 mode_ = 0;
    i32 entityLimit_ = 12;
    f32 entityDistance_ = 40;
    f32 frameMs_ = 0;      // smoothed
    bool measured_ = false;
    f32 zombiesAge_ = 1e9f;  // aggregate refresh age; entity mode reads every rendered frame
    std::string zombieLine_;
    // Copy display values, never retain object pointers across a streamed area or rebirth.
    LabelLayout labelLayout_;
    struct Entity {
        u64 id = 0;
        core::Vec3 position;
        std::array<std::string, 4> lines;
        bool dead = false;
    };
    std::vector<Entity> entities_;
    std::string zombieLevel_;
    std::vector<u32> zombieWorlds_;
    std::array<f32, 240> frameHistory_{};
    size_t historyNext_ = 0, historyCount_ = 0;
    const f32* timescale_ = nullptr;
};

}  // namespace devconsole
