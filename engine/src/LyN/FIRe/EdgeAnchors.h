#pragma once

#include <string>

#include "Gear/Types.h"

// The screen edge a HUD element belongs to, for the widescreen setting "Aspect: Fill" (docs/after-finishing/widescreen.md,
// 4.5). Nothing in the original: every movie is show-all fitted to the 800 x 450 display and nothing is drawn outside it.
// A draw that sits in an anchored element of the movie is tagged with the element's edge (DrawState::anchor); the host
// moves it out by the margin of that edge when the real window is larger than the 16:9 safe area. [I]: the table is read
// from the movies' timelines (their instance names and places, python -m zombi.feu), not from the exe.

namespace LyN::FIRe {

// The edge: Left, Right, Top, Bottom, or a corner; Cover scales the element about the display's centre to cover the
// real viewport (the hit flash, the scope's black surround); SpanX stretches the element sideways only, to the window's
// two sides (the menus' bands: the description's and the buttons'); Backdrop scales the element about the display's
// centre by the same factor both ways, the smaller side's, so a picture covers the real viewport without being stretched
// (the pause menu's wall)
enum class Anchor : u8 {
    None,
    Left,
    Right,
    Top,
    Bottom,
    TopLeft,
    TopRight,
    BottomLeft,
    BottomRight,
    Cover,
    SpanX,
    Backdrop,
};

// The anchor of the element a movie's instance name stands for (None when the table has not got it)
Anchor edgeAnchorOf(const std::string& instanceName);

}  // namespace LyN::FIRe
