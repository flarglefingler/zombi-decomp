#pragma once

// Console (Windows): gives the GUI-subsystem ZOMBI.exe its terminal back (Console.cpp). Windows only; the other operating
// systems have no such thing to ask for and Main.cpp does not call it there. Ours, not the original's.

namespace Host::Platform {

// When the program was started from a terminal (cmd, PowerShell, Wine's console), attaches to it and points any of
// standard input, output and error that has no handle at it, so the tool modes print where the tester started them. A
// start from Explorer or a shortcut has no terminal to attach to: nothing changes and no window opens.
void attachParentConsole();

}  // namespace Host::Platform
