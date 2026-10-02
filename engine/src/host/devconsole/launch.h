#pragma once

#include <string>
#include <vector>

#include "devconsole/parser.h"

// zd_viewer's launch as the developer console sees it (docs/devconsole.md, Launch): the +commands
// on its command line, the user's config folder with autoexec.cfg, and a restart of the viewer with
// other arguments (map, restart).
namespace devconsole {

struct Launch {
    // The viewer's own arguments (argv[0] first, the +commands taken out), for a restart
    std::vector<std::string> viewerArgs;
    // The +commands in order: `+name value...` (every word up to the next + or -- word), `+set name
    // value` as `name value`, `+exec file`
    std::vector<Words> commands;
    // No window: --screenshot, --replay or --list-wogs. autoexec.cfg runs only in the live window,
    // so a user's config never changes an offscreen render (tools/regress.sh's)
    bool offscreen = false;

    // Takes the +commands out of argv (argc shrinks), so the viewer's own parser never sees them.
    static Launch take(int& argc, char** argv);
};

// The user's config folder, outside the repository: ~/Library/Application Support/zdecomp (made
// when first needed), or ZD_CONFIG_DIR. Holds autoexec.cfg and the console's history.
std::string configDir();

// A config file for exec: the path as given (absolute, or from the working directory), else in
// the config folder, with ".cfg" added when it has no extension. Empty when there's none.
std::string findConfig(const std::string& name);

// Replaces the process with zd_viewer started again (the same executable, the working directory
// and environment kept, so the environment variables the console set carry over) with these
// arguments. Returns only if it couldn't (logged).
void restartViewer(const std::vector<std::string>& args);

}  // namespace devconsole
