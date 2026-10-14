#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

#include "core/types.h"

// The developer console's variables and commands: ours, not the game's (docs/devconsole.md). The
// console is a tool of zd_viewer's (host/devconsole), like Source's; the two names it borrows from
// Source's console, ConVar and ConCommand, carry the zd_ prefix.
namespace devconsole {

enum Flags : u32 {
    kNeedsRestart = 1u << 0,  // read when the level loads: takes effect at the next map or restart
    kDev = 1u << 1,           // changes the game (a tools-only stand-in, docs/deviations.md 7)
    kNotKept = 1u << 2,       // a command that map and restart don't replay (setpos, quit...)
    kLiveOnly = 1u << 3,      // needs the live window (not a --screenshot run)
};

// A console variable. Its value lives where it acts (a renderer setting, an environment variable,
// the console's own state) and is read and written through get and set, so it never goes stale and
// the environment variable that set it first stays its first value.
struct zd_ConVar {
    enum class Type { Bool, Int, Float, String };
    std::string name, help;
    Type type = Type::String;
    std::string defaultValue;  // what `reset` sets: the game's own frame (the switch off)
    std::string envVar;        // the ZD_* environment variable that gives its first value, if any
    u32 flags = 0;
    f64 min = -1e300, max = 1e300;  // a number's range
    std::function<std::string()> get;
    std::function<void(const std::string&)> set;  // gets a value checked against the type and range
    // Optional additional constraint; false leaves the current value intact and reports error.
    std::function<bool(const std::string&, std::string& error)> validate;
};

using Args = std::vector<std::string>;  // a command's words after its name

struct zd_ConCommand {
    std::string name, usage, help;  // usage: the arguments ("x y z [yaw]")
    u32 flags = 0;
    std::function<void(const Args&)> run = {};
    // Tab's completions of the argument being typed (its text so far); none by default
    std::function<std::vector<std::string>(const std::string&)> complete = {};
};

// The variables and commands by name (lower case: names are case-insensitive, as in Source).
class Registry {
public:
    zd_ConVar& add(zd_ConVar var);
    zd_ConCommand& add(zd_ConCommand command);
    zd_ConVar* var(const std::string& name);
    zd_ConCommand* command(const std::string& name);
    // Every name that starts with the prefix, sorted
    std::vector<std::string> complete(const std::string& prefix) const;
    const std::map<std::string, zd_ConVar>& vars() const { return vars_; }
    const std::map<std::string, zd_ConCommand>& commands() const { return commands_; }

private:
    std::map<std::string, zd_ConVar> vars_;
    std::map<std::string, zd_ConCommand> commands_;
};

std::string lower(std::string s);

// A typed value checked against the variable: true with `out` normalised (a Bool "0" or "1", an Int
// in decimal, a Float as typed), false with `error` saying why.
bool checkValue(const zd_ConVar& var, const std::string& in, std::string& out, std::string& error);

// Variables bound to a value in memory, for a setting that is read every frame.
zd_ConVar bindBool(std::string name, bool* value, std::string help, bool defaultValue = false);
zd_ConVar bindInt(std::string name, i32* value, std::string help, i32 defaultValue, i32 min, i32 max);
zd_ConVar bindFloat(std::string name, f32* value, std::string help, f32 defaultValue, f32 min, f32 max);
zd_ConVar bindString(std::string name, std::string* value, std::string help);

// A variable bound to an environment variable that the code reads with getenv when it needs it:
// every use for the live ones, the level's load for kNeedsRestart ones (whose value a map or restart
// then carries over, since the new process inherits the environment). A Bool sets the variable to
// 1 or removes it (the code tests whether it's there); a String sets it, or removes it when empty.
zd_ConVar bindEnv(std::string name, std::string envVar, zd_ConVar::Type type, std::string help, u32 flags);

}  // namespace devconsole
