#pragma once

// The command-line tools' and the headless mode's answer to an uncaught exception: print what was
// thrown and exit with status 3. Without it the exception aborts the process, which makes macOS
// show its "quit unexpectedly" window (it takes the screen, and a bad argument in a scripted run is
// all it takes). The windowed game doesn't install it: a crash there should leave its report.
namespace core {
void installFatalHandler();

// The offline entry points (headless mode, the tools, a screenshot or front-end-play run) must never write the
// player's real saves or config: when ZD_SAVE_DIR / ZD_CONFIG_DIR are unset they are pointed at a fresh temporary
// folder (removed at exit), with one line on stderr. installFatalHandler calls it, so every such entry point has it.
// To read the real saves from a tool, set ZD_SAVE_DIR to the real folder explicitly.
void isolateUserFolders();
}  // namespace core
