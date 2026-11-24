#pragma once

// FatalBox: the message box a windowed run shows before it ends, and the handler that shows it for an uncaught exception.
//
// The exe has six message boxes, all at start-up (docs/after-finishing/wave8-logging-parity.md, 2.1): `MessageBoxA` with the
// title "Startup error" for the five boot failures (0x45BED0) and "Error" for the audio device (0x45BCB6). A failed assert
// is a breakpoint and an uncaught exception Windows' own crash dialog. Ours adds a box for those two as well, in the
// windowed game only (docs/deviations.md, Fatal errors); the offline runs (the headless mode, the tools, a screenshot)
// never show one and keep their exit status.
//
// Gear cannot call the window system, so a windowed run hands this layer the platform's function once
// (Host::Platform::fatalBox, installed by Host/App/Main.cpp); until then nothing shows a box.
namespace Gear {

// The title of the box for an uncaught exception or a failed assert (ours: the exe's two titles are "Startup error" and
// "Error", Host/App/StartupError.cpp)
constexpr const char* kFatalBoxTitle = "Fatal error";

using FatalBoxFunction = void (*)(const char* title, const char* text);

// The windowed run's box: the platform's blocking message box with one button. nullptr (the start) shows none.
void setFatalBox(FatalBoxFunction function);

// True once a windowed run has set it
bool fatalBoxInstalled();

// Shows a box titled `title` with `text` and returns after the user's click. ZD_FATAL_BOX=print writes
// "fatal-box: <title>: <text>" to stderr instead (for the regression checks and for runs without a screen), even when no
// box function is set. Does nothing otherwise when none is, and from a thread other than the main one (a box blocks
// until the click: it could wait for a main thread that waits for it). Before anything is shown the text is written into
// the log sinks as "fatal-box: <title>: <text>" (LogSink.h): to the log file of a windowed run, and to stderr in the print mode.
void fatalBox(const char* title, const char* text);

// The windowed game's answer to an uncaught exception (installFatalHandler, Log.h, is the offline runs'): the text on
// stderr as "fatal: <what>", a box titled kFatalBoxTitle with <what> (from the main thread; a worker thread keeps the crash), then
// exit status 3. The exe's crash is Windows' report, so this is ours.
void installWindowedFatalHandler();

}  // namespace Gear
