#pragma once

#include "Gear/Core/Types.h"

namespace core {

// The C runtime's rand() for the game thread (MSVCR110's, imported by the exe and the DLL): holdrand
// × 214013 + 2531011 and bits 16..30 of the new value. Its state is the calling thread's and starts
// at 1 (_initptd), so every caller on the game thread draws from one sequence.
struct CrtRand {
    u32 holdrand = 1;
    i32 next() {
        holdrand = holdrand * 214013u + 2531011u;
        return i32((holdrand >> 16) & 0x7FFF);
    }
};

// The engine's one (engine.exe's image; the gamecode reaches it through msvcr110::Interface). Made
// with the draws the exe makes before any game code runs: the post chain's glitch effect
// (0x520DF0, made by 0x4B8170 when the display's view is created at the start, 0x45B830 ->
// 0x478140 -> 0x4832c0 -> 0x484060) fills a table of 0x24C2 words with rand(); the effect's later
// draws (0x521110, 0x520FA0) run only while that effect is on (mask bit 10: no shipped setting) and
// the nav modifiers' ids (0x76C080) come from the loader thread's own state or from copies no
// campaign object makes (docs/deviations.md T335).
CrtRand& crtRand();

}  // namespace core
