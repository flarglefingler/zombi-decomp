#pragma once

#include <cstdio>
#include <mutex>
#include <string>
#include <vector>

// The engine's log lines in the developer console's scrollback (docs/devconsole.md). The log
// (core/log.h) and everything else that prints to stdio's stderr, the gamecode library's copy of
// the log included, writes to the process's stderr FILE; while a LogCapture lives, that FILE is
// one of ours that writes every byte straight on to file descriptor 2, as stderr did (unbuffered,
// in the same call, so the terminal's output stays byte for byte what it was and nothing is lost if
// the process dies), and keeps the complete lines for the console. Writes that skip stdio (os_log,
// a raw write to fd 2) aren't seen.
namespace devconsole {

class LogCapture {
public:
    LogCapture();
    ~LogCapture();
    LogCapture(const LogCapture&) = delete;
    LogCapture& operator=(const LogCapture&) = delete;

    // The lines completed since the last call (any thread may have written them)
    std::vector<std::string> take();
    // Writes a line to the terminal only (fd 2), not into the capture: the console's own output,
    // which it adds to its scrollback itself
    static void writeThrough(const std::string& line);

private:
    static int write(void* cookie, const char* data, int size);
    FILE* original_ = nullptr;
    FILE* stream_ = nullptr;
    std::mutex mutex_;
    std::string partial_;
    std::vector<std::string> lines_;
};

}  // namespace devconsole
