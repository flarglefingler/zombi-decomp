#pragma once

#include <string>

#include "Gear/Types.h"

// HudLogs (header): HudHitScreen.
// Folded together in wave 4 from the files below (docs/after-finishing/target-structure.csv); each part keeps its
// own comments, addresses and markers:
//   hud_subtitle.h                 (no class of its own)
//   hud_hit_screen.h               HudHitScreen

namespace Rabbids {

// The dialogues' subtitle on the TV (0x1012ED30, the HUD's code without its instance): FIRe's player 9
// (HUD_VIDEO) cleared (pushSubtitleTextEvent "0", ""), the text sent in pieces of 254 characters
// (pushSubtitleTextEvent with `show`'s "%d" and each piece), then displaySubtitleEvent with `show`, the
// duration in milliseconds ("%f") and whether the text language is Japanese (TeXTs vt+0x18, 0x1A).
// docs/gameplay/flow/dialogues.md 4.
void hudSubtitle(bool show, const char* text, f32 duration);

// The HUD's hit screen (its +0x48: 0x18 bytes, no vtable, constructor 0x1012C5F0 with
// "hitScreen" and frame 2; no RTTI, so the name is ours): the clip of that _fireDPSId, which every update sends
// its alpha, visibility and frame while its element is valid (0x1012C6D0).
class HudHitScreen {
public:
    // 0x1012C5F0: alpha 100, hidden
    HudHitScreen(const std::string& dpsId, i32 frame, u32 player);

    // 0x1012C640: its element removed while its player is active
    ~HudHitScreen();

    // 0x1012C6D0: the alpha (FIRe refuses its default 100: outside 0-1), shown with flag 1, the
    // frame stopped
    void update();

    // 0x1012C740: its movie element made
    void elementCreate();

    // 0x1012C690: the alpha the next updates send
    void alphaSet(f32 a) { alpha_ = a; }

    // 0x1012C6B0: shown or not (bit 1)
    void visibleSet(bool v) { bits_ = (bits_ & ~1u) | (v ? 1u : 0u); }

private:
    u32 player_ = 0;     // +0x00
    std::string dpsId_;  // +0x04
    i32 element_ = -1;   // +0x08
    f32 alpha_ = 100;    // +0x0C
    i32 frame_ = 0;      // +0x10
    u32 bits_ = 0;       // +0x14: 1 shown
};

}  // namespace Rabbids
