#pragma once

// The command-line tools' and the headless mode's answer to an uncaught exception: print what was
// thrown and exit with status 3. Without it the exception aborts the process, which makes macOS
// show its "quit unexpectedly" window (it takes the screen, and a bad argument in a scripted run is
// all it takes). The windowed game doesn't install it: a crash there should leave its report.
namespace core {
void installFatalHandler();
}
