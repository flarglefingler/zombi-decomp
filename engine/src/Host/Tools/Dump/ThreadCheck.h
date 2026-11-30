#pragma once

// zd_dump --check-thread (ThreadCheck.cpp): the primitives of Gear/Thread (Event, RecursiveMutex, Thread) and the
// render thread's hand-over protocol on them (docs/after-finishing/render-thread.md, 1.2 to 1.6): two threads pass 10,000
// frames through a Start and a Finish event under the device mutex, with no lost wake-up and no deadlock at the stop.
// Prints one "ok" or "FAIL" line per check, returns 1 when one failed, needs no game data.
namespace Host::Tools {
int threadCheck();
}  // namespace Host::Tools
