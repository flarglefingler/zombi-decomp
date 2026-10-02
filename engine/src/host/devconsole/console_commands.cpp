// The console's own commands (docs/devconsole.md, Commands): help, find, cvarlist, echo, exec,
// clear, quit, toggle, reset.

#include <algorithm>
#include <cstdlib>
#include <filesystem>

#include "devconsole/console.h"

namespace devconsole {

namespace {

std::string flagText(u32 flags, const std::string& envVar) {
    std::string s;
    if (!envVar.empty()) s += " [" + envVar + "]";
    if (flags & kNeedsRestart) s += " [restart]";
    if (flags & kDev) s += " [dev]";
    if (flags & kLiveOnly) s += " [window]";
    return s;
}

}  // namespace

void Console::registerCoreCommands() {
    auto describeVar = [this](const zd_ConVar& v) {
        printf(Level::Info, "%-22s = \"%s\"%s", v.name.c_str(), v.get().c_str(), flagText(v.flags, v.envVar).c_str());
    };
    auto describeCommand = [this](const zd_ConCommand& c) {
        printf(Level::Info, "%-22s %s%s", c.name.c_str(), c.usage.c_str(), flagText(c.flags, "").c_str());
    };

    registry_.add({"help", "[name]", "What a variable or command does; without a name, how the console works", 0,
                   [this](const Args& a) {
                       if (a.empty()) {
                           print(Level::Info,
                                 "The developer console (docs/devconsole.md). `name` shows a variable, `name value` sets it, "
                                 "commands take their arguments; `;` separates commands, \"quotes\" keep spaces.\n"
                                 "cvarlist [text] lists everything, find <text> searches names and help, help <name> explains "
                                 "one. Tab completes, Up/Down go through the history, PageUp/PageDown or the wheel scroll.\n"
                                 "[restart]: read when the level loads (map or restart applies it); [dev]: changes the game "
                                 "(a tools-only stand-in); [ZD_...]: the environment variable that gives its first value.");
                           return;
                       }
                       if (const zd_ConVar* v = registry_.var(a[0])) {
                           printf(Level::Info, "%s = \"%s\" (default \"%s\")%s", v->name.c_str(), v->get().c_str(),
                                  v->defaultValue.c_str(), flagText(v->flags, v->envVar).c_str());
                           if (!v->help.empty()) print(Level::Help, "  " + v->help);
                       } else if (const zd_ConCommand* c = registry_.command(a[0])) {
                           printf(Level::Info, "%s %s%s", c->name.c_str(), c->usage.c_str(), flagText(c->flags, "").c_str());
                           if (!c->help.empty()) print(Level::Help, "  " + c->help);
                       } else {
                           printf(Level::Warn, "help: no variable or command \"%s\"", a[0].c_str());
                       }
                   }});
    registry_.add({"find", "<text>", "The variables and commands whose name or help contains the text", 0, [this, describeVar, describeCommand](const Args& a) {
                       if (a.empty()) {
                           print(Level::Warn, "find <text>");
                           return;
                       }
                       const std::string t = lower(a[0]);
                       size_t n = 0;
                       for (const auto& [name, v] : registry_.vars())
                           if (name.find(t) != std::string::npos || lower(v.help).find(t) != std::string::npos ||
                               lower(v.envVar).find(t) != std::string::npos)
                               describeVar(v), n++;
                       for (const auto& [name, c] : registry_.commands())
                           if (name.find(t) != std::string::npos || lower(c.help).find(t) != std::string::npos)
                               describeCommand(c), n++;
                       if (!n) printf(Level::Info, "find: nothing matches \"%s\"", a[0].c_str());
                   }});
    registry_.add({"cvarlist", "[text]", "Every variable and command (or those whose name starts with the text)", 0,
                   [this, describeVar, describeCommand](const Args& a) {
                       const std::string t = a.empty() ? "" : lower(a[0]);
                       size_t n = 0;
                       for (const auto& [name, v] : registry_.vars())
                           if (name.compare(0, t.size(), t) == 0) describeVar(v), n++;
                       for (const auto& [name, c] : registry_.commands())
                           if (name.compare(0, t.size(), t) == 0) describeCommand(c), n++;
                       printf(Level::Info, "%zu of %zu", n, registry_.vars().size() + registry_.commands().size());
                   }});
    registry_.add({"echo", "<text>", "Prints the text", 0, [this](const Args& a) {
                       std::string s;
                       for (size_t i = 0; i < a.size(); i++) s += (i ? " " : "") + a[i];
                       print(Level::Info, s);
                   }});
    registry_.add({"exec", "<file>", "Runs a config file's commands: the path, or a file in the config folder (\".cfg\" optional)", 0,
                   [this](const Args& a) {
                       if (a.empty()) {
                           printf(Level::Warn, "exec <file> (the config folder: %s)", configDir().c_str());
                           return;
                       }
                       std::string text, path;
                       if (!readConfig(a[0], text, path)) {
                           printf(Level::Warn, "exec: no file \"%s\" (nor in %s)", a[0].c_str(), configDir().c_str());
                           return;
                       }
                       if (++execs_ > 64) {
                           printf(Level::Warn, "exec: %s: too many files at once (a file that execs itself?)", path.c_str());
                           return;
                       }
                       printf(Level::Info, "exec %s", path.c_str());
                       // its commands next, before what followed exec (a wait in the file holds both)
                       std::vector<Words> commands = parseCommands(text);
                       for (auto it = commands.rbegin(); it != commands.rend(); ++it) queue_.push_front({std::move(*it), false});
                   },
                   [](const std::string& prefix) {  // the config folder's .cfg files
                       std::vector<std::string> out;
                       std::error_code ec;
                       for (const auto& e : std::filesystem::directory_iterator(configDir(), ec)) {
                           const std::string name = e.path().filename().string();
                           if (e.path().extension() == ".cfg" && name.compare(0, prefix.size(), prefix) == 0) out.push_back(name);
                       }
                       std::sort(out.begin(), out.end());
                       return out;
                   }});
    registry_.add({"wait", "[frames]",
                   "Holds the commands after it for that many frames of the live window (1 by default): +screenshot "
                   "shot.png +wait 2 +quit. Offscreen it does nothing",
                   0, [this](const Args& a) {
                       if (launch_.offscreen) return;
                       waitFrames_ = u32(std::max(1, a.empty() ? 1 : std::atoi(a[0].c_str())));
                   }});
    registry_.add({"clear", "", "Empties the scrollback", kNotKept, [this](const Args&) { clear(); }});
    auto quit = [this](const Args&) {
        if (onQuit) onQuit();
        else std::exit(0);
    };
    registry_.add({"quit", "", "Closes the viewer", kNotKept, quit});
    registry_.add({"exit", "", "Closes the viewer (quit)", kNotKept, quit});
    registry_.add({"toggle", "<variable> [a b]", "Switches a variable between 0 and 1 (or between a and b)", 0, [this](const Args& a) {
                       zd_ConVar* v = a.empty() ? nullptr : registry_.var(a[0]);
                       if (!v) {
                           print(Level::Warn, "toggle <variable> [a b]");
                           return;
                       }
                       const std::string x = a.size() >= 3 ? a[1] : "0", y = a.size() >= 3 ? a[2] : "1";
                       setVar(*v, v->get() == y ? x : y);
                       printf(Level::Info, "%s = \"%s\"", v->name.c_str(), v->get().c_str());
                   }});
    registry_.add({"reset", "<variable>", "Sets a variable back to its default (the game's own frame)", 0, [this](const Args& a) {
                       zd_ConVar* v = a.empty() ? nullptr : registry_.var(a[0]);
                       if (!v) {
                           print(Level::Warn, "reset <variable>");
                           return;
                       }
                       setVar(*v, v->defaultValue);
                       printf(Level::Info, "%s = \"%s\"", v->name.c_str(), v->get().c_str());
                   }});
}

}  // namespace devconsole
