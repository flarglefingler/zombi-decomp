#pragma once

// ZOMBI's window (viewer.cpp lists the options): launched plainly, the game's boot (the logos, the
// start screen, the menu); with a level state or worlds, a direct start or a free camera; with
// --screenshot and the like, an offscreen render. windowTitle: "ZOMBI" (main.cpp).
int viewerMain(int argc, char** argv, const char* windowTitle);
