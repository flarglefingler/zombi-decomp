#pragma once

// ZOMBI's headless mode (`ZOMBI --headless <Data dir> ...`, docs/engine.md, The ZOMBI app): the
// player run through the engine without a window, its numbers printed, for the regression checks
// (player.cpp lists the options). App/main.cpp calls it with argv[1] the Data folder, as the
// former zd_player's command line had it.
int headlessMain(int argc, char** argv);
