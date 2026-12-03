#pragma once

// CrashLog: the windowed game's record of a crash, ours (docs/after-finishing/coop.md 12.29; the original has none). A crash
// (a bad memory access, a bad instruction, an arithmetic fault: SIGSEGV, SIGBUS, SIGILL, SIGFPE) writes "fatal: crash: signal
// N (NAME)" and the stack's frames to stderr and to the log file (LogFile.h, where the windowed game keeps its log), then
// the process ends as it would have (the signal's own way, so the OS's crash report is made too). A failed assert's abort is
// left to the assert's own text (Assert.h).
namespace Gear {

// Puts the handler in for the four signals (once; again does nothing)
void installCrashLog();

}  // namespace Gear
