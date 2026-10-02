#pragma once

#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "devconsole/launch.h"
#include "devconsole/log_capture.h"
#include "devconsole/parser.h"
#include "devconsole/registry.h"

// The developer console's core (docs/devconsole.md): the variables and commands, running command
// lines, the scrollback (its own output and the engine's log), and the start-up's commands. Ours,
// not the game's; the window's part is view.h.
namespace devconsole {

enum class Level : u8 { Info, Warn, Error, Echo, Help };

struct Line {
    std::string text;
    Level level = Level::Info;
};

class Console {
public:
    explicit Console(Launch launch);

    Registry& registry() { return registry_; }
    const Launch& launch() const { return launch_; }

    // Runs a command line (or a file's text): its commands in order. `typed`: shows it in the
    // scrollback first ("] line"), as typed lines are.
    void execute(const std::string& text, bool typed = false);
    void run(const Words& words);
    // `name value`: checks the value, sets it and says what it did (with "takes effect at the next
    // map or restart" for a kNeedsRestart variable). False when the value doesn't fit.
    bool setVar(zd_ConVar& var, const std::string& value, bool quiet = false);
    // The text of a config file: exec's, without the commands' output
    bool readConfig(const std::string& name, std::string& text, std::string& path);

    // Output: into the scrollback and on to the terminal (stderr), so a run from a shell shows it too
    void print(Level level, const std::string& text);
    void printf(Level level, const char* fmt, ...) __attribute__((format(printf, 3, 4)));
    const std::deque<Line>& lines() const { return lines_; }
    u64 linesAdded() const { return added_; }  // grows with every line, for the view to follow
    void clear() { lines_.clear(); }
    // Moves the log lines written since the last call into the scrollback (every frame)
    void pollLog();

    // The start-up (docs/devconsole.md, Launch): autoexec.cfg (live window only), then the
    // +commands. applyEarly (before the level loads) sets their kNeedsRestart variables, which the
    // load reads; runStartup (after it) runs everything, once.
    void applyEarly();
    void runStartup();
    bool started() const { return started_; }
    // Every frame of the live window: `wait`'s count, then the commands it held
    void frame();

    // What a map or restart passes the new process (after its other arguments): the +commands of
    // this launch that aren't variables, and `+name value` for each variable whose value changed
    // since the console started, except those flagged kNotKept.
    std::vector<std::string> restartArguments() const;

    // `quit`: the window's way to close (the live window's), or the process's exit
    std::function<void()> onQuit;

private:
    void registerCoreCommands();
    std::vector<Words> startupCommands();
    void expand(const Words& words, std::vector<Words>& out, int depth);
    void push(Level level, const std::string& text);

    Launch launch_;
    Registry registry_;
    std::unique_ptr<LogCapture> log_;
    std::deque<Line> lines_;
    u64 added_ = 0;
    bool started_ = false;
    // The commands to run, in order (a line's, the start-up's; an exec'd file's go first): `wait`
    // holds the rest for frames of the live window
    struct Queued {
        Words words;
        bool echo = false;  // shown as "] command" when it runs (the start-up's)
    };
    std::deque<Queued> queue_;
    u32 waitFrames_ = 0;
    u32 execs_ = 0;  // exec's files queued since the queue was last empty (a file that execs itself stops)
    void drain();
    std::map<std::string, std::string> startValues_;  // each variable's value when it was first seen
    std::vector<Words> startup_;
    bool startupCollected_ = false;
};

}  // namespace devconsole
