#pragma once

// ZOMBI's window (Viewer.cpp lists the options): launched plainly, the game's boot (the logos, the
// start screen, the menu); with a level state or worlds, a direct start or a free camera; with
// --screenshot and the like, an offscreen render.
//
// argc, argv: the command line. windowTitle: "ZOMBI" (Main.cpp). Returns the process's exit code
// (0 done, 1 a run that failed, 2 a command line it can't use).
int viewerMain(int argc, char** argv, const char* windowTitle);
