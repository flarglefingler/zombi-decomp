#pragma once

#include <atomic>
#include <functional>
#include <string>

#include "Gear/Types.h"

// What the packer reports while it works, for both front ends (the command line, and later the game's first-run
// screen): the phase, items and bytes done of the phase's totals, and the file at hand. The sink is called from
// whichever thread made the progress, at most every few milliseconds; it must be quick and thread safe.
// A CancelToken stops a run at the next item; a cancelled pack leaves no index, so it is never taken for a finished one.
// Ours.

namespace Host::DataPack {

struct Progress {
    std::string phase;  // "scan", "classify", "pack", "verify", "source"
    u64 done = 0;
    u64 total = 0;
    u64 bytesDone = 0;
    u64 bytesTotal = 0;
    std::string current;  // the name of the file at hand, when there is one
};

using ProgressSink = std::function<void(const Progress&)>;

class CancelToken {
public:
    void cancel() { cancelled_ = true; }
    bool cancelled() const { return cancelled_; }

private:
    std::atomic<bool> cancelled_{false};
};

class Cancelled : public std::runtime_error {
public:
    Cancelled() : std::runtime_error("cancelled") {}
};

}  // namespace Host::DataPack
